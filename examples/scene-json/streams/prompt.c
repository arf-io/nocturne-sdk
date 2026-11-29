/* The prompt catalogue's formulas: the breathing caret and the header fill. */
#include "streams.h"

#include "../../prompt-catalog/looks.h"

NtResult register_prompt_stream(NtScene *scene)
{
    const NtSceneCallback breathe = {
        .name = "prompt-breathe", .kind = NT_SCENE_CALLBACK_FUNCTION, .function = (void (*)(void))prompt_breathe,
        .signature = "caret-style", .help = "The compact prompt's breathing caret tint."};
    const NtSceneCallback header = {
        .name = "prompt-header-fill", .kind = NT_SCENE_CALLBACK_PAINT_HOOK, .paint = {.before = prompt_header_fill},
        .help = "0x0b1118 mixed in at 0.9 beneath a node."};
    NtResult r = nt_scene_register_callback(scene, &breathe);
    return r ? r : nt_scene_register_callback(scene, &header);
}
