# Contributing to Alt Right Click

Small, focused changes are welcome. Explain the problem before proposing a broad redesign; the maintainer decides what fits this tool. For bugs, include the app version, Windows version, architecture and the smallest sanitized config that reproduces the behavior.

Build and test in a disposable Windows user profile using the [development guide](https://supermarsx.github.io/altrightclick/development.html). Test the ordinary click, the remapped click, a drag and clean exit. Keep tests independent of personal input, configs, scheduled tasks and services. Never collect somebody’s keystrokes or record another person's desktop for a reproduction. Document behavior changes, and distinguish native tests from cross-builds.

Use the pull request checklist and follow the [code of conduct](code_of_conduct.md).
