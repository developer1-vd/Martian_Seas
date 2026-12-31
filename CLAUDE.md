# Notes for Claude

- **Protected code:** never edit `cpp/protected/`, `cmake/fingerprint.cmake`,
  `tools/sign-build.sh`, `.github/workflows/sign.yml` or `.github/CODEOWNERS`
  unless the owner explicitly asks for that change. See `cpp/protected/README.md`.
- Any other code change alters the game's fingerprint; the `sign.yml` workflow
  signs it after the push. Don't add or edit lines in
  `cpp/protected/signatures.txt` by hand.
