#pragma once

#include <nds/ndstypes.h>
#include "aura/pico_loader_header.h"

/// @brief Struct representing a single Action Replay cheat opcode.
typedef struct
{
    /// @brief The first part of the opcode.
    u32 a;

    /// @brief The second part of the opcode.
    u32 b;
} pload_cheat_opcode_t;

/// @brief Struct representing a single Action Replay cheat.
typedef struct
{
    /// @brief Length of \see opcodes in bytes.
    u32 length;

    /// @brief The cheat opcodes.
    pload_cheat_opcode_t opcodes[1];
} pload_cheat_t;

/// @brief Struct representing one or more cheats. Cheats are adjacent starting from the firstCheat field.
typedef struct
{
    /// @brief Length of this stucture (length field + numberOfCheats field + all cheats).
    u32 length;

    /// @brief The number of cheats.
    u32 numberOfCheats;

    /// @brief The first cheat.
    pload_cheat_t firstCheat;
} pload_cheats_t;
