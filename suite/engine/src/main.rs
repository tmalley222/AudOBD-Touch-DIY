//! One private child process per operation. Never log a raw request, event or serial line.
#![forbid(unsafe_code)]
use audobd_engine::{Event, Fault, Host, Request, Result, run};
use std::io::{self, BufRead, Read, Write};
use std::sync::mpsc::{self, Receiver, TryRecvError};
use std::time::Duration;

fn read_request() -> Result<Request> {
    let mut b = Vec::new();
    io::stdin()
        .lock()
        .take(2049)
        .read_until(b'\n', &mut b)
        .map_err(|_| Fault::Protocol)?;
    if b.is_empty() {
        return Err(Fault::Cancelled);
    }
    if b.len() > 2048 || b.last() != Some(&b'\n') {
        return Err(Fault::Protocol);
    }
    serde_json::from_slice(&b).map_err(|_| Fault::Protocol)
}
struct Pipes(Receiver<Result<Request>>);
impl Host for Pipes {
    fn emit(&mut self, e: Event) -> Result<()> {
        let mut out = io::stdout().lock();
        serde_json::to_writer(&mut out, &e).map_err(|_| Fault::Protocol)?;
        out.write_all(b"\n")
            .and_then(|_| out.flush())
            .map_err(|_| Fault::Protocol)
    }
    fn receive(&mut self) -> Result<Request> {
        self.0
            .recv_timeout(Duration::from_secs(185))
            .map_err(|_| Fault::Expired)?
    }
    fn poll_cancel(&mut self) -> Result<()> {
        match self.0.try_recv() {
            Err(TryRecvError::Empty) => Ok(()),
            Ok(Ok(Request::Cancel))
            | Err(TryRecvError::Disconnected)
            | Ok(Err(Fault::Cancelled)) => Err(Fault::Cancelled),
            _ => Err(Fault::Protocol),
        }
    }
}
fn main() -> std::process::ExitCode {
    std::panic::set_hook(Box::new(|_| {}));
    let args: Vec<_> = std::env::args_os().skip(1).collect();
    if args.len() == 2 && args[0] == "--suite" {
        return if audobd_engine::suite::main(args[1].clone().into()) {
            std::process::ExitCode::SUCCESS
        } else {
            std::process::ExitCode::FAILURE
        };
    }
    if !args.is_empty() {
        return std::process::ExitCode::FAILURE;
    }
    let (sender, receiver) = mpsc::sync_channel(2);
    std::thread::spawn(move || {
        loop {
            let msg = read_request();
            let stop = msg.is_err();
            if sender.send(msg).is_err() || stop {
                break;
            }
        }
    });
    let mut pipe = Pipes(receiver);
    match pipe.receive().and_then(|req| run(req, &mut pipe)) {
        Ok(()) => std::process::ExitCode::SUCCESS,
        Err(code) => {
            let _ = pipe.emit(Event::Error { code });
            std::process::ExitCode::FAILURE
        }
    }
}
