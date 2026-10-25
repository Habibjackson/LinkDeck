# Contributing to LinkDeck

Read `README.md`, `protocol/v1.md`, and the relevant `docs/adr/` entry before
editing. Inspect the repository and existing conventions first. Keep desktop
domain interfaces in `desktop/core`, operating-system and transport code in
`desktop/adapters`, the D-Bus service in `desktop/daemon`, and view state in
`desktop/app`. Android components remain under `android/app`; no QML file owns
network sockets, SQL, or trust decisions.

Changes to the wire protocol require a documented compatibility rule and
shared fixtures. Every connection must authenticate the pinned peer. Never log
pairing tokens, private keys, message bodies, notification content, or private
file paths. Request Android permissions only when their feature is activated.
Call and iOS controls remain absent until their physical proof gates pass.

Before submitting a change, build the affected platform and run relevant tests:

```sh
cmake --build build
ctest --test-dir build --output-on-failure
cmake --build build --target linkdeck_qmllint
cd android && ./gradlew :app:testDebugUnitTest
```

Report the files changed, the exact tests run and their results, and any
remaining limitation. Do not change another contributor's assigned files or
overwrite unrelated work. Keep secrets, SDK installations, and build output
out of Git.
