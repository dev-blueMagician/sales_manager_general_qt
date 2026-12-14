#ifndef SM_KEYGENCLI_H
#define SM_KEYGENCLI_H

#include <QStringList>

namespace sm {

// The key generator's command line, for scripts and for making the mock development key pair:
//
//   SalesKeygen create <key file>                          makes a key pair, prints the public key line
//   SalesKeygen issue <machine code> --key <file> [--note <text>]
//   SalesKeygen reset <reset request> --key <file> --confirmed [--note <text>]
//   SalesKeygen public-key <key file>
//   SalesKeygen machine-code                               prints this PC's machine code
//
// The passphrase comes from the SALESKEYGEN_PASSPHRASE environment variable. Results go to standard output, which
// works when the output is redirected or piped. Returns the process exit code.
int runKeygenCommand(const QStringList &arguments);

} // namespace sm

#endif
