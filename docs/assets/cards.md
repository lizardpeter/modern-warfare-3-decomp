# Calling cards and emblems

Reader: `tools/assets/cards.py`. The tables are string tables of the startup zones (the later zone wins: patch_mp's
mp/cardtitletable.csv replaces code_post_gfx_mp's):

- `mp/cardtitletable.csv`, calling cards (titles), 512 rows: id, the name's localize key, the material, then the
  unlock columns;
- `mp/cardicontable.csv`, emblems, 350 rows: id, material, an unused column, the description's localize key;
- `mp/cardnameplatetable.csv`, 2 rows: id, material.

Each material (common_mp: iw5_cardtitle_*, cardicon_*, rank_*) is read with material.py, its colour map's image
with image.py (images/<name>.iwi). All 512 titles and 350 emblems resolve to a picture (the default name plate's material, playercard_blank_bg, is
named only by its table: no MP zone and no archive has it); names come from the
localize entries (PLAYERCARDS_TITLE_FNG is "FNG").

    python3 tools/assets/cards.py <exe> <zone dir> <install> --png DIR --json cards.json

Rust: `misc::cards` in the `iw5zone` crate, checked against cards.py by `tests/assets/readers_check.py`.
