# CoD4 BSP regression fixtures

These are compact, real-data fixtures derived from the CoD4 version-22 test maps in
[`snake-biscuits/bsp_tool`](https://github.com/snake-biscuits/bsp_tool), commit
`5584955b233b7448e9e7ef5c7bd4415aedc4a970` (GPL-3.0; see `LICENSE.txt`).

For each original file, the directory entries for these lumps were retained in their
original order and their payload bytes were copied verbatim:

- `0x00` materials
- `0x04` planes
- `0x05` brush sides
- `0x08` brushes
- `0x09`, `0x0A`, `0x0B` layered render geometry
- `0x25` models
- `0x27` entities
- `0x2F`, `0x30`, `0x31` simple render geometry

Unrelated lighting, portal, visibility, and other payloads were omitted. The compact
files are new containers with zero alignment padding; they are not synthetic brush or
geometry data. The original files and SHA-256 hashes were:

| Fixture | Original path in `bsp_tool` | Original bytes | Original SHA-256 |
|---|---|---:|---|
| `mp_lobby.d3dbsp` | `tests/maps/Call of Duty 4/mp/mp_lobby.d3dbsp` | 3151024 | `1bb914071edd7586437b5456bfbcc1024c1716a9e0c770df1ead5c2bdf7e5804` |
| `mp_test.d3dbsp` | `tests/maps/Call of Duty 4/mp/mp_test.d3dbsp` | 3763128 | `b08a8d7cb9f36ea17ca51a2011cac40426b899c96be646b31b64cac5e5bf921e` |
| `test.d3dbsp` | `tests/maps/Call of Duty 4/test.d3dbsp` | 3310912 | `68fbe9782aad2973bc9bb6a9d1479cb14c1a7895b6e1147477616684920ef933` |
| `test_traverses.d3dbsp` | `tests/maps/Call of Duty 4/test_traverses.d3dbsp` | 3616264 | `8c530ec2548dcd85cd3ffa9d0a6ee6897262014562e0374adff9dc0aa5fad141` |

The corresponding Git blob IDs are `8841d1f7e174f0dbeff5d10f927a2d2eef096f1b`,
`33430487608d1cee7365e38ae2b99a9fae6d0fd9`,
`6b0ad34feb702e28615a7cf195bdaaef6c06c0df`, and
`26722cb855699fddf29b5dedd26e67c1260ebd37`, respectively.

The source `.map` files are not necessarily from the same revision as their BSP files.
In particular, `test_traverses` and `mp_test` must not be used as brush-order or
entity-ownership oracles. The fixtures test container/lump decoding and geometric
validity, not a presumed source-map ordering relationship.
