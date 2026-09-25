#!/usr/bin/env python3
"""Patch a 3.3.5a Spell.dbc to use Cyclops Tool for profession tools."""

import argparse
import pathlib
import struct


CYCLOPS_TOOL_ITEM = 990204
PROFESSION_SKILLS = {
    129,  # First Aid
    164,  # Blacksmithing
    165,  # Leatherworking
    171,  # Alchemy
    182,  # Herbalism
    185,  # Cooking
    186,  # Mining
    197,  # Tailoring
    202,  # Engineering
    333,  # Enchanting
    356,  # Fishing
    393,  # Skinning
    755,  # Jewelcrafting
    773,  # Inscription
}


def read_dbc(path: pathlib.Path, expected_fields: int):
    data = bytearray(path.read_bytes())
    magic, rows, fields, record_size, string_size = struct.unpack_from(
        "<4s4I", data, 0
    )
    if magic != b"WDBC" or fields != expected_fields:
        raise ValueError(
            f"{path}: expected WDBC with {expected_fields} fields, got "
            f"magic={magic!r}, fields={fields}"
        )
    if len(data) != 20 + rows * record_size + string_size:
        raise ValueError(f"{path}: inconsistent WDBC size")
    return data, rows, fields, record_size


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("spell_dbc", type=pathlib.Path)
    parser.add_argument("skill_line_ability_dbc", type=pathlib.Path)
    parser.add_argument("output", type=pathlib.Path)
    args = parser.parse_args()

    skill_data, skill_rows, _, skill_record_size = read_dbc(
        args.skill_line_ability_dbc, 14
    )
    profession_spells = set()
    for row in range(skill_rows):
        offset = 20 + row * skill_record_size
        _, skill_line, spell_id = struct.unpack_from("<3I", skill_data, offset)
        if skill_line in PROFESSION_SKILLS:
            profession_spells.add(spell_id)

    spell_data, spell_rows, _, spell_record_size = read_dbc(args.spell_dbc, 234)
    changed = tools_changed = stations_changed = 0
    for row in range(spell_rows):
        offset = 20 + row * spell_record_size
        spell_id = struct.unpack_from("<I", spell_data, offset)[0]
        if spell_id not in profession_spells:
            continue

        fields = list(struct.unpack_from("<234I", spell_data, offset))
        has_tool = any(fields[index] for index in (50, 51, 222, 223))
        has_station = fields[18] != 0
        if not has_tool and not has_station:
            continue

        if has_tool:
            fields[50] = CYCLOPS_TOOL_ITEM
            fields[51] = 0
            fields[222] = 0
            fields[223] = 0
            tools_changed += 1
        if has_station:
            fields[18] = 0
            stations_changed += 1
        struct.pack_into("<234I", spell_data, offset, *fields)
        changed += 1

    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_bytes(spell_data)
    print(
        f"Patched {changed} profession spells: {tools_changed} tool checks -> "
        f"item {CYCLOPS_TOOL_ITEM}; removed {stations_changed} station checks."
    )


if __name__ == "__main__":
    main()
