#!/usr/bin/env bash
# mod-wow-progression database loader hook. Existing guild_progression_* table names are retained.

MOD_WOW_PROGRESSION_ROOT="$( cd "$( dirname "${BASH_SOURCE[0]}" )/" && pwd )"

DB_CHARACTERS_CUSTOM_PATHS+=(
    "$MOD_WOW_PROGRESSION_ROOT/data/sql/characters"
)
DB_WORLD_CUSTOM_PATHS+=(
    "$MOD_WOW_PROGRESSION_ROOT/data/sql/world"
)
