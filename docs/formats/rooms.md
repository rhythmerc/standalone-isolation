# The rooms' cubes

Pictures of a level's rooms, a cube each, for reflections. Read by `src/formats/rooms.*`; checked on every level of the install.

- **Which placement has which**: `world/environmentmap.bin`: a magic, 1, a count, then a pair for each: a placement of `models.mvr`, and
  its room or -1. The last word is how many rooms there are. A placement that is not listed, or has -1, keeps its material's own cube.
- **The rooms**: `EnvironmentMap` entities in `world/commands.pak`. An entity's parameters are pairs of a name and where its value is
  (in words of four bytes; the value follows a word for its type):

  | Name | Hash | |
  |---|---|---|
  | `Texture_Index` | `216acd77` | the level's texture |
  | `environmentmap_index` | `92f6c521` | the room's number |
  | `position` | `b3d785e3` | where the cube was taken; the last of the run |
  | `ColourFactor` | `526910a1` | if there: 0 to 255 |
  | `EmissiveFactor` | `365eed8c` | if there; else 1 |
  | `Texture` | `50eab6d8` | the texture's name |

- **A name's hash**: SHA-1 of the name; its first 16 bytes, each four turned round, as upper case hexadecimal digits; SHA-1 of those; its
  first four bytes.
- **A cube**: 128 texels a side, +x -x +y -y +z -z, each side with its mips (7, already blurred; a few have one). Taken in the world's own
  axes: painted back on the walls from its place it lies on them.
- **A room's walls** are not in the files. We take the middle distance to the occluders on each side of where the cube was taken; where
  those are open there, or hold less than a third of the room's placements, where those placements are.
