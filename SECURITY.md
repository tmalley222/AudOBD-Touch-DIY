# Report a security or privacy problem

For an exposed recording, a pairing or update problem that could allow unauthorized access, or a leaked credential, keep the details out of public issues and pull requests.

[Report a vulnerability privately on GitHub](https://github.com/tmalley222/AudOBD-Touch-DIY/security/advisories/new). Sign in and check that the form says **Report a vulnerability**. If the form is unavailable, ask the maintainer to restore private reporting. Keep the public request to that sentence alone.

Reports are welcome for AudOBD Touch firmware, [AudOBD Flasher for Windows and Mac](docs/build.md) and AudOBD Suite. Flasher writes firmware to a physical display over USB after you confirm the installation. Suite uses a virtual display. The standalone firmware leaves the phone service off.

Include the revision, affected component, likely impact and the shortest reproduction you can make using simulated data. Leave out keys, addresses, identifiers, raw logs, routes and recordings. Only use equipment you own and have permission to test.

If the issue could affect the car, stop using the gauge as soon as you can safely park. Follow the vehicle manufacturer's guidance for warnings.

## What maintainers check

Reproduce on a disposable setup. Check which versions and stored data are affected. For a confirmed leak, limit access, remove exposed copies where possible and replace compromised credentials. Test the fix with synthetic data. Preserve USB-only updates and the separation between Flasher and the virtual display in Suite. Share affected versions and recovery steps without publishing personal information.
