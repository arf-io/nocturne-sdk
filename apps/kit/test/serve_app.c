/* The smallest application on the kit, linked with the kit's test build
 * (nocturne_kit_test, NK_TEST_SEAMS) so kit_serve can shorten the interval
 * after which an unused address is renewed. Never installed. */
#include "nk.h"

int main(int argc, char **argv)
{
    NtTree *tree = NULL;
    if (nt_tree_create(NULL, &tree) != NT_RESULT_OK) return 1;
    const NkAppOptions options = {.name = "kit test", .tree = tree, .matte = {12, 14, 20, 255}};
    const int status = nk_app_run(&options, &argc, argv);
    nt_tree_destroy(tree);
    return status;
}
