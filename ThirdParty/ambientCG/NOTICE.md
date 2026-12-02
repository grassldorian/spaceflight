# ambientCG surface textures

The spacecraft and ground detail textures come from [ambientCG](https://ambientcg.com),
whose assets are released under the **Creative Commons CC0 1.0 Universal** licence
(public domain; no attribution required, credited here anyway). They were
downloaded on 2026-12-01 as the 2K JPG packages into `Data/Raw/ambientcg/<Set>/`
(not in git), prepared by `Tools/Content/make_textures.py` (1024 px colour,
DirectX normal and packed AO/roughness/metalness maps) and imported into
`Content/PlanetSim/Surfaces/<Set>` by `Tools/ue.ps1 content`.

| Set | Used for |
|---|---|
| Styrofoam004 | Painted panels (micro texture) and insulation foam (`MI_Part_Paint`, `MI_Part_Foam`) |
| Metal009 | Brushed metal: engines, decouplers, legs (`MI_Part_Metal`) |
| Rock030 | Charred ablator (`MI_Part_Ablator`); rock on slopes on the Moon, Earth and other rocky bodies |
| Tiles140 | Thermal protection tiles (`MI_Part_Tiles`) |
| Concrete034 | Concrete (`MI_Part_Concrete`) |
| Ground054 | Lunar regolith and the generic rocky-body ground |
| Ground097 | Martian sand ripples |
| Rock029 | Martian rock on slopes |
| Grass004 | Earth's ground |
| Ground091, Snow006, MetalPlates017A | Downloaded and imported, not used yet |
