/* The generated version header matches itself and the MAJOR.MINOR.PATCH form. */
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "version.h"

int main(void)
{
    char built[32];
    snprintf(built, sizeof built, "%d.%d.%d%s", DASH_VERSION_MAJOR, DASH_VERSION_MINOR, DASH_VERSION_PATCH,
             DASH_VERSION_SUFFIX);
    assert(strcmp(built, DASH_VERSION) == 0);
    assert(DASH_VERSION_MAJOR >= 0 && DASH_VERSION_MINOR >= 0 && DASH_VERSION_PATCH >= 0);
    puts("test_version ok");
    return 0;
}
