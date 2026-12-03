# ambientCG surface textures

The spacecraft, launch site and ground detail textures come from [ambientCG](https://ambientcg.com),
whose assets are released under the **Creative Commons CC0 1.0 Universal** licence
(public domain; no attribution required, credited here anyway). They were
downloaded on 2026-12-01 (the last eight in the table on 2026-12-03) as the 2K JPG packages into `Data/Raw/ambientcg/<Set>/`
(not in git), prepared by `Tools/Content/make_textures.py` (1024 px colour,
DirectX normal and packed AO/roughness/metalness maps) and imported into
`Content/PlanetSim/Surfaces/<Set>` by `Tools/ue.ps1 content`.

| Set | Used for |
|---|---|
| Styrofoam004 | Painted panels (micro texture) and insulation foam (`MI_Part_Paint`, `MI_Part_Foam`) |
| Metal009 | Brushed metal: engines, decouplers, legs (`MI_Part_Metal`) |
| Rock030 | Charred ablator (`MI_Part_Ablator`); the flame deflector and tree bark at the launch site; rock on slopes on the Moon, Earth and other rocky bodies |
| Tiles140 | Thermal protection tiles (`MI_Part_Tiles`) |
| Concrete034 | Concrete (`MI_Part_Concrete`); the launch site's slabs, the high bay's floor and the dirt on everything in the open (`M_Site`) |
| Ground054 | Lunar regolith and the generic rocky-body ground |
| Ground097 | Martian sand ripples |
| Rock029 | Martian rock on slopes |
| Grass004 | Earth's ground and the launch site's lawns |
| Ground091, Snow006, MetalPlates017A | Downloaded and imported, not used yet |
| CorrugatedSteel005 | Ribbed walls (`MI_Site_Corrugated`, `MI_Site_Cladding`) |
| PaintedMetal012 | Worn paint on steel (`MI_Site_Steel`, `MI_Site_Yellow`, `MI_Site_White`) |
| Asphalt031, Gravel043 | The launch site's roads, car parks and gravel |
| Concrete031 | Concrete cast in panels: walls, and the pad's slopes (`MI_Site_Concrete`, `MI_Site_Slope`) |
| MetalWalkway010 | Walkways and stairs (`MI_Site_Grating`) |
| MetalPlates006 | Tread plate (`MI_Site_DeckPlate`) |
| Bricks105 | The flame trench's bricks (`MI_Site_Brick`, `MI_Site_Firebrick`) |
