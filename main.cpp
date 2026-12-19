// SPDX-License-Identifier: MIT
#include "app/application.h"
#include "launcher/update_check.h"

#include <string_view>

auto main(int argc, char** argv) -> int
{
    if (argc > 1 && std::string_view(argv[1]) == "--check-game-update")
        return spatula::runUpdateCheck(argc, argv);
    return spatula::runApplication(argc, argv);
}
