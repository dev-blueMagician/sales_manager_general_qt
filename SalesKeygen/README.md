# Mock development key pair

This folder holds the **mock** vendor key pair that development builds use (FR-L7). It is committed on purpose, so
the project can be built and activated from the repository alone.

| File | What it is |
| --- | --- |
| `vendor_private.smkey` | The private key, encrypted with the passphrase `mock-sales-passphrase-2026` |
| `issued_keys.csv` | SalesKeygen's log of the keys and codes issued with it |

Its public key is `SM_MOCK_VENDOR_PUBLIC_KEY` in `src/core/licence/vendorpublickey.h`, and, until a real key pair
replaces it, `SM_VENDOR_PUBLIC_KEY` as well.

**Anyone who can read this repository can issue licence keys that builds with this public key accept.** That is fine
for development and nothing else. `tools\package.ps1` refuses to make a release while `SM_VENDOR_PUBLIC_KEY` is the
mock key, unless given `-AllowMockKey`, and such a zip's name ends in `-MOCK-KEY`.

## Activating a PC for development

Each PC needs its own key, because a key is made for one machine code. All of this works without internet.

1. Start `SalesManager.exe` on the PC to activate. With no licence it shows **Activate Sales Manager** and this PC's
   machine code: 20 letters and digits in groups of five. Press **Copy**, or write it down.
2. On any PC with a built `SalesKeygen.exe` (it can be the same one), start it, choose **Open key file...** and pick
   `SalesKeygen\vendor_private.smkey` in the repository.
3. Choose **Licence key, from a machine code**, paste the code into **Code from the shop**, and write a note for the
   log, such as "Laptop, development".
4. Press **Issue** and give the passphrase `mock-sales-passphrase-2026`. Press **Copy**, or **Save as file...** to
   save `licence.key`.
5. Back in Sales Manager, paste the key (or **Load from file...**) and press **Activate**.

From a shell, the same can be done without the window:

```sh
SALESKEYGEN_PASSPHRASE="mock-sales-passphrase-2026" build/bin/SalesKeygen.exe issue <machine code> \
    --key SalesKeygen/vendor_private.smkey --note "Laptop, development"
```

Good to know:

- The app saves the key as `licence.key` in its data folder. A data folder set with `SALES_MANAGER_DATA_DIR` has its
  own `licence.key`, so the app asks again there; the same key works, because it is for the PC, not the folder.
- SalesKeygen adds a line to `issued_keys.csv` here. Commit it, so the log stays complete.
- A password reset code is issued the same way: choose **Password reset code, from a reset request**, paste the
  30-character request the app shows under **Forgot password...**, and tick that you have confirmed who is asking.
- The machine code changes when Windows is reinstalled or the system disk is replaced or reformatted. Issue a new key
  for the new code.

## Before the app goes to any shop

1. In SalesKeygen choose **Create new key pair...** with a long, secret passphrase. It is saved in
   `Documents\SalesKeygen` by default, outside the repository; keep it there or anywhere else that isn't the
   repository, with a copy offline.
2. Put the line it shows into `vendorpublickey.h` as `SM_VENDOR_PUBLIC_KEY` (leave `SM_MOCK_VENDOR_PUBLIC_KEY` as it
   is), rebuild, and run the tests.
3. Make the release. Keys issued with this mock pair stop working with it.

`.gitignore` lets only the key file and log in this folder through, so a real key file or log anywhere else in the
repository is still left out.
