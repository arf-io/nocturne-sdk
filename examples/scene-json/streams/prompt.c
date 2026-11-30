/* The prompt catalogue's header fill, and its breathing caret under the
 * name its documents use (the SDK's nt_caret_breathe, also registered by
 * the stock vocabulary as "caret-breathe"). */
#include "streams.h"

#include "../../prompt-catalog/looks.h"

#include <nocturne/prompt_material.h>

NtResult register_prompt_stream(NtScene *scene)
{
    const NtSceneCallback breathe = {
        .name = "prompt-breathe", .kind = NT_SCENE_CALLBACK_FUNCTION, .function = (void (*)(void))nt_caret_breathe,
        .signature = "caret-style", .help = "The compact prompt's breathing caret tint."};
    const NtSceneCallback header = {
        .name = "prompt-header-fill", .kind = NT_SCENE_CALLBACK_PAINT_HOOK, .paint = {.before = prompt_header_fill},
        .help = "0x0b1118 mixed in at 0.9 beneath a node."};
    NtResult r = nt_scene_register_callback(scene, &breathe);
    return r ? r : nt_scene_register_callback(scene, &header);
}
