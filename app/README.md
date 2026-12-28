# Mizunagi app

A web app for Mizunagi. It shows the device in 3D with its LED meter and live spectrum. Press the EQ key on the desk to edit the filters over WebHID.

## Run it

Install Node.js 26 and pnpm, then run the following from `app/`.

```sh
pnpm install
pnpm dev
```

Open the printed address in Chrome or Edge on a computer and select **Connect**. Add `?fake` to the address to use a simulated board. The simulated board is only in development builds.

On Linux, grant your user access to the board with the [udev rule](../firmware/README.md#flash-via-rom-usb). Without the rule the browser lists Mizunagi but cannot open it.

`pnpm build` writes a static site to `dist/`. Serve it over HTTPS or from `localhost`, as WebHID requires.

## Limits

- Volume and mute are read-only. The firmware takes them from USB audio controls and the buttons on the device.
- The firmware does not report the LED mode. The app always shows the VU meter, with the volume bar and blinking states on top.
- One client at a time can receive meters. A second tab can still edit the EQ.

See [AGENTS.md](AGENTS.md) for development.
