# Monocypher

Monocypher 4.0.2, from https://monocypher.org/download/monocypher-4.0.2.tar.gz (the same file as the GitHub release), with SHA-256 `38d07179738c0c90677dba3ceb7a7b8496bcfea758ba1a53e803fed30ae0879c`. The files are copied from the release unchanged: `src/monocypher.c` and `src/monocypher.h`, `src/optional/monocypher-ed25519.c` and `src/optional/monocypher-ed25519.h`, and `LICENCE.md`. Monocypher is under the 2-clause BSD licence or CC0, at the user's choice.

The core uses it to check an update's Ed25519 signature (`../../src/signature.cpp`): SHA-512 and the EdDSA check. Do not edit these files; take a newer release whole.
