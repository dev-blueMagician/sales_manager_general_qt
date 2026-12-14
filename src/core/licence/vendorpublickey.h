#ifndef SM_VENDORPUBLICKEY_H
#define SM_VENDORPUBLICKEY_H

// The vendor's Ed25519 public key, built into SalesManager.exe (FR-L6). It is public, so it is safe to commit; the
// matching private key stays with the vendor and is never committed.
//
// SalesKeygen shows the line to paste here when it creates a key pair. After changing it, rebuild and run the
// tests; every shop then needs a new licence key. All zeros is the placeholder for a build without a vendor key,
// which accepts no key at all.
//
// SM_MOCK_VENDOR_PUBLIC_KEY is the MOCK development key pair in SalesKeygen/ (FR-L7), made on 2026-12-06 with a
// passphrase that isn't secret. While SM_VENDOR_PUBLIC_KEY equals it, tools\package.ps1 refuses to make a release
// unless told to. Replace SM_VENDOR_PUBLIC_KEY with a real key before the app goes to any shop, and leave the mock
// line as it is.
#define SM_VENDOR_PUBLIC_KEY "c23d7548969298a588567fbb3abd92cad5f3247e60b10049fd73f92d1dfdd0aa"
#define SM_MOCK_VENDOR_PUBLIC_KEY "c23d7548969298a588567fbb3abd92cad5f3247e60b10049fd73f92d1dfdd0aa"

#endif
