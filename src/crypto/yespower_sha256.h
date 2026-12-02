// Copyright (c) 2026 The Sugarchain En developers
// Distributed under the MIT software license, see the accompanying file COPYING.

#ifndef BITCOIN_CRYPTO_YESPOWER_SHA256_H
#define BITCOIN_CRYPTO_YESPOWER_SHA256_H

#ifdef WIN32
/** Read-only identity of the embedded Yespower SHA compressor; no selection changes. */
const char* WindowsYespowerSHA256Backend();
#endif

#endif // BITCOIN_CRYPTO_YESPOWER_SHA256_H
