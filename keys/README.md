# Keys

**These are development keys, committed on purpose so that CI and anyone
cloning the repository can build, sign and boot a complete demo. They protect
nothing.** A real product generates its release key offline (or inside an
HSM / cloud KMS), never commits it, and compiles only the *public* half into
the bootloader with `ironsign.py export-c`.

| File | Role |
|---|---|
| `dev_signing_key.pem` | signs the demo application images |
| `dev_rotation_key.pem` | second trusted key, demonstrates key rotation: images signed with either key are accepted, so the fleet can move to a new key before the old one is retired |
