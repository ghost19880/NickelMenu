<h1 align="center">NickelMenu</h1>

The easiest way to launch custom scripts, change hidden settings, and run actions on Kobo eReaders.

See the [website](https://pgaskin.net/NickelMenu) and [thread on MobileRead](https://mobileread.com/forums/showthread.php?t=329525) for screenshots and more details.

Firmware 5.x is not supported yet.

## About this fork
This is an unofficial fork of [pgaskin/NickelMenu](https://github.com/pgaskin/NickelMenu). Please don't report issues with it to the original project. The website and the MobileRead thread are about the original version, which doesn't include these changes.

**Status:** it builds with the official toolchain, the unit tests pass, and the used symbols were checked against firmware 4.9 to 4.44. It has been tested and works on a Kobo Libra H2O with firmware 4.38.23852, but it hasn't been tried on other models. Back up your eReader first.

Main changes (see [res/doc](./res/doc) for the details):

- Submenus which open beside the main menu, separators, section titles, check marks for toggles, and an optional native style.
- Items which run on startup, sleep, wake, or when a key is pressed.
- The chapter, book title, author, and ID can be used in selection menu items.
- Invalid config lines are skipped and reported instead of disabling the entire config.
- More settings and views, and better errors for `cmd_output`.
- Fixes for the `u` and `x` selection transformations (they were swapped), escaping, custom button icons, and memory leaks.
- Startup items aren't skipped anymore if the eReader was connected over USB shortly after the previous startup.
- Setting dark mode to the state it's already in doesn't redraw the book anymore (e.g., when waking from sleep).

Changes in behaviour: the button is hidden if there are only items in other menus, it has a different default icon, and configs which relied on `u` and `x` being swapped need to be updated.

Credits: the main menu popover appearance options are by Nathan Fushia, the additional selection menu arguments are based on an unmerged branch by Patrick Gaskin, and the active icon and search submenu fixes are based on ideas from the forks by THE-XSX and Nico Verbruggen.

## Installation
You can download the latest pre-built package of this fork from the [releases](https://github.com/ghost19880/NickelMenu/releases/latest) page. The original version is available [here](https://github.com/pgaskin/NickelMenu/releases).

After you download the package, copy `KoboRoot.tgz` into the `.kobo` folder of your eReader, then eject it.

After it installs, you will find a new menu item named `NickelMenu` with further instructions which you can also read [here](./res/doc).

To uninstall NickelMenu, just create a new file named `uninstall` in `.adds/nm/`, or trigger the failsafe mechanism by immediately powering off the Kobo after it starts booting.

Most errors, if any, will be displayed as a menu item in the main menu. If no new menu entries appear here after a reboot, try reinstalling NickelMenu. If that still doesn't work, connect over telnet or SSH and check the output of `logread`.

## Compiling

NickelMenu is designed to be compiled with [NickelTC](https://github.com/pgaskin/NickelTC). To compile it with Docker/Podman, use `docker run --volume="$PWD:$PWD" --user="$(id --user):$(id --group)" --workdir="$PWD" --env=HOME --entrypoint=make --rm -it ghcr.io/pgaskin/nickeltc:1.0 all koboroot`. To compile it on the host, use `make CROSS_COMPILE=/path/to/nickeltc/bin/arm-nickel-linux-gnueabihf-`.

<!-- TODO: a lot more stuff -->
