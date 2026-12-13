#include "command_policy.h"

#include <stddef.h>
#include <string.h>

int assistant_command_allowed(const char *command) {
    static const char *const allowed[] = {
        "date",
        "pwd",
        "uname -a",
        "df -h /data",
        "id",
        "getprop ro.build.version.release"
    };

    if (command == NULL) {
        return 0;
    }

    for (size_t i = 0; i < sizeof(allowed) / sizeof(allowed[0]); ++i) {
        if (strcmp(command, allowed[i]) == 0) {
            return 1;
        }
    }
    return 0;
}
