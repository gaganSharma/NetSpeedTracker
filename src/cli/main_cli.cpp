#include "netspeed/cli/CommandCenter.h"

int wmain(int argc, wchar_t* argv[]) {
    netspeed::cli::CommandCenter cli;
    return cli.Run(argc, argv);
}
