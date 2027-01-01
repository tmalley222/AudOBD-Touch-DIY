// Drive the same compiled touchscreen view as the card build, with the
// recording task replaced by state transitions. No real SD card or Bluetooth.
#define main touchChecks
#include "test_touch.cpp"
#undef main
#include "touch_ui.cpp"

std::string monitorLabels();
int monitorBounds(const char *);
static CardState mockState = CardState::Off;
static int starts = 0, finishes = 0;
static const char *status = "Off";
CardState cardState() { return mockState; }
const char *cardStatus() { return status; }
uint32_t cardDrops() { return 12; }
void cardEnable() { ++starts;mockState=CardState::Checking;status="Checking"; }
void cardFinish() { ++finishes;mockState=CardState::Closing;status="Finishing"; }
void displayed(const char *name) {
 frame();
 CHECK(!monitorBounds(name));
 CHECK(monitorLabels().find(name) != std::string::npos);
}
int main() {
 store.begin();viewsBegin();fakeNow=100000;touchUiBegin();wobble=0;
 f.phone=false;phones=0;f.car=false;f.adapter=false;fakeCX=0;
 frame();settle();
 tap(295,221);tap(233,60);tap(208,211);tap(66,56);
 CHECK(view==V_LINK);displayed("Card logging");tap(101,57);
 CHECK(view==V_CARD);displayed("Enable this boot");CHECK(starts==0);
 store.set(SIG_VEHICLE_SPEED,22,VALID,fakeNow,fakeNow);tap(172,201);
 CHECK(starts==0);toastUntil=0;displayed("Park before changing");
 store.set(SIG_VEHICLE_SPEED,0,VALID,fakeNow,fakeNow);frame();
 tap(172,201);CHECK(starts==1);displayed("Checking");tap(172,201);CHECK(starts==1);
 mockState=CardState::Ready;status="Ready";displayed("Finish logging");
 mockState=CardState::Recording;status="Recording";displayed("Dropped frames: 12");
 tap(128,204);CHECK(finishes==1);displayed("Finishing");
 mockState=CardState::Closed;status="Closed";displayed("Closed");
 tap(172,201);CHECK(starts==1 && finishes==1);
 mockState=CardState::Error;status="Card error";displayed("Card error");
 home();page=PG_DRIVE;f.car=true;f.adapter=true;fakeCX=0x0200000000abull;
 run(5);settle();lastTouch=fakeNow;displayed("!");
 tap(294,20);CHECK(view==V_CARD);displayed("Card error");
 puts("Card consent UI passed");
}
