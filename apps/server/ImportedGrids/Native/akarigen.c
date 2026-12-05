#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include "puzzles.h"

int main(int argc, char **argv)
{
    if (argc != 4 || strlen(argv[1]) != 2 || argv[1][strspn(argv[1], "0123456789")] ||
        !argv[2][0] || strlen(argv[2]) > 64 || argv[2][strspn(argv[2], "0123456789abcdef")] ||
        strlen(argv[3]) != 1 || argv[3][0] < '0' || argv[3][0] > '2') {
        fputs("Usage: akarigen SIZE HEX_SEED DIFFICULTY(0-2)\n", stderr);
        return 2;
    }
    int size = atoi(argv[1]);
    if (size < 25 || size > 50 || size % 5) return 2;
    struct rlimit memory = {256UL * 1024 * 1024, 256UL * 1024 * 1024};
    struct rlimit core = {0, 0};
    if (setrlimit(RLIMIT_AS, &memory) || setrlimit(RLIMIT_CORE, &core))
        fatal("Could not limit native Akari resources.");
    char encoded[32];
    snprintf(encoded, sizeof encoded, "%dx%db20s2d%s", size, size, argv[3]);
    game_params *params = thegame.default_params();
    thegame.decode_params(params, encoded);
    if (thegame.validate_params(params, true)) fatal("Invalid Akari parameters.");
    random_state *random = random_new(argv[2], strlen(argv[2]));
    char *aux = NULL;
    char *description = thegame.new_desc(params, random, &aux, false);
    if (!description || thegame.validate_desc(params, description))
        fatal("Invalid generated Akari layout.");
    puts(description);
    sfree(aux);
    sfree(description);
    random_free(random);
    thegame.free_params(params);
    return 0;
}
