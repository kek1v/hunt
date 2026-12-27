# Montana Advanced Volumetric Fog System — Architecture & Reference

> Target platform: Unreal Engine 5.9 (`L_HuntReserve_2500`, World Partition)
> Weather baseline: Permanently overcast Montana / Northern Rockies (`BP_MontanaAtmosphere`)

---

## 1. System Overview & Layer Responsibilities

The fog system separates visual and performance responsibilities across five coordinated UE 5.9 subsystems (no duplicated Sky Atmosphere, Sky Light, Directional Light, or Exponential Height Fog actors):

| Layer | Technology / Asset | Responsibility |
| :--- | :--- | :--- |
| Global atmospheric perspective | Existing `ValleyMist_HeightFog` (`ExponentialHeightFogComponent`) | Map-wide ~150 m visibility fog across all elevations (`FogDensity = 0.030`, `FogHeightFalloff = 0.005`, `StartDistance = 500 cm`, `FogMaxOpacity = 1.0`) plus `SecondFogData` (`FogDensity = 0.014`, `HeightFalloff = 0.045`, `HeightOffset = -2000`) for thicker low-lying valley/river mist. |
| 3D volumetric depth | Built-in Volumetric Fog on `ValleyMist_HeightFog` | Natural light-fog scattering across the full `15000 cm` (`150 m`) visibility range using cool neutral overcast albedo `(198, 206, 216)`, zero emissive, low directional anisotropy (`0.12`), minimal `DirectionalLight` volumetric scattering (`0.20` — no sunny god rays), and diffuse `SkyLight` scattering (`1.15`). |
| Geographic fog concentrations | `BP_MontanaFogZone` (`LocalFogVolumeComponent` + optional `SplineComponent`) | 19 spatially-loaded, Z-flattened elliptical Local Fog Volumes across 7 terrain archetypes (Riverbanks, Streams, Forest Valleys, Terrain Depressions, Dense Forest Interiors, Mountain Slopes, Wet Clearings), including 3 slow spline-drifting valley/river fog banks. |
| Dynamic drifting fog wisps | `NS_MontanaVolumeFog` + `M_MontanaVolumetricFog_Master` (`MD_Volume`) | 6 spatially-loaded Niagara patches (`ET_MontanaFogScalability`, 180 m culling) spawning 6–8 large, slow-drifting 3D volumetric fog puffs voxelized into the Volumetric Fog froxel grid with dual-octave world-space 3D Perlin-Worley noise (`VT_PerlinWorley_Balanced`). |
| Central control & shared wind | `BP_MontanaFogController` + `MPC_MontanaFog` | Event-driven controller (zero `Event Tick`) exposing all 11 global/local/wind parameters and 4 scalability presets (`Low`, `Medium`, `High`, `Epic`). |

---

## 2. Created & Modified Assets

### Materials & Parameter Collection
- `Content/Environment/Atmosphere/MPC_MontanaFog.uasset` — Shared `MaterialParameterCollection`:
  - **Scalars:** `FogWindSpeed`, `FogDriftSpeed`, `FogNoiseScale`, `LocalFogIntensity`, `ValleyFogIntensity`, `RiverFogIntensity`, `GroundFogDensity`
  - **Vectors:** `FogWindDirection` (normalized XY), `FogAlbedoColor` (cool neutral grey)
- `Content/Environment/Atmosphere/Fog/M_MontanaVolumetricFog_Master.uasset` — Volume Domain (`MD_Volume`, `BLEND_Additive`, `UsedWithNiagaraSprites = True`, `UsedWithNiagaraMeshParticles = True`):
  - Samples `/Engine/EngineSky/VolumetricClouds/VT_PerlinWorley_Balanced` at two non-harmonic world-space scales (`NoiseTilingMacro`, `NoiseTilingDetail`) scrolling along `MPC_MontanaFog.FogWindDirection` at distinct speeds (`1.0x` and `1.37x`) for organic shape evolution with zero texture swimming and zero tiling.
  - Per-particle smooth radial falloff (`ParticlePositionWS` / `ParticleRadius`, cubic `EdgeFalloffPower`) combined with a ground-hugging vertical gradient (`GroundHugBias`) and `ParticleColor.A` lifetime fade (`0 → 1 → 0`).
  - Extinction is wired to `MP_SubsurfaceColor` (the Volume Domain `Extinction` output pin in UE 5.9), clamped (`<= 0.045`), with `Emissive = 0` to prevent opaque spheres and temporal froxel ghosting.
  - Compiled cost: `343` PS instructions, `1` sampler, `5` texture samples.
- Material Instances:
  - `Content/Environment/Atmosphere/Fog/MI_MontanaFog_GroundDrift.uasset` — forest floor wisps between tree trunks (`ExtinctionScale = 0.022`, `EdgeFalloffPower = 3.2`).
  - `Content/Environment/Atmosphere/Fog/MI_MontanaFog_RiverMist.uasset` — humid river & stream mist (`ExtinctionScale = 0.030`, `EdgeFalloffPower = 3.0`).
  - `Content/Environment/Atmosphere/Fog/MI_MontanaFog_ValleyBank.uasset` — broad valley fog banks (`ExtinctionScale = 0.020`, `EdgeFalloffPower = 3.2`).

### Niagara System & Scalability
- `Content/Environment/Atmosphere/Fog/NS_MontanaVolumeFog.uasset` — Lightweight CPU emitter (`MontanaVolumeFogBank`, `SpawnRate = 0.22/s`, `Lifetime = 28–40 s`, `WarmupTime = 18 s`, fixed bounds `±34 m`) using `NiagaraSpriteRendererProperties` with `MI_MontanaFog_GroundDrift` (`MD_Volume`) so UE5 voxelizes each 11–20 m particle as a true 3D volumetric sphere rather than translucent 2D billboards.
- `Content/Environment/Atmosphere/Fog/ET_MontanaFogScalability.uasset` — `NiagaraEffectType` enforcing `180 m` distance culling (`DEACTIVATE_IMMEDIATE`).

### Blueprints & Enums
- `Content/Environment/Atmosphere/Fog/E_MontanaFogZoneType.uasset` — `Riverbank`, `Stream`, `ForestValley`, `TerrainDepression`, `DenseForestInterior`, `MountainSlope`, `WetClearing`.
- `Content/Environment/Atmosphere/Fog/E_MontanaFogQuality.uasset` — `Low`, `Medium`, `High`, `Epic`.
- `Content/Environment/Atmosphere/Fog/BP_MontanaFogZone.uasset` — Reusable spatially-loaded Local Fog Zone actor (`LocalFogVolumeComponent` + optional `DriftSpline`). `Event Tick` is disabled; spline-drifting banks (`bEnableSplineDrift = True`) use a lightweight `0.05 s` looping timer (`UpdateSplineDrift`) with smooth sinusoidal motion along `DriftSpline`.
- `Content/Environment/Atmosphere/BP_MontanaFogController.uasset` — Always-loaded (`bIsSpatiallyLoaded = False`), zero-Tick central controller exposing:
  - `GlobalFogDensity`, `GroundFogDensity`, `FogVisibilityDistance`, `FogHeightFalloff`
  - `ValleyFogIntensity`, `RiverFogIntensity`, `LocalFogIntensity`
  - `FogWindDirection`, `FogWindSpeed`, `FogDriftSpeed`, `FogNoiseScale`
  - `FogQuality` (`E_MontanaFogQuality`), `ApplyFogSettings` (CallInEditor), `ApplyQualityPreset` (CallInEditor)

---

## 3. Scalability Presets (`Config/DefaultScalability.ini` & `BP_MontanaFogController`)

UE 5.9 accepts the volumetric fog grid and filtering settings in `DefaultScalability.ini`. The local fog tile limits below come from `BP_MontanaFogController::ApplyQualityPreset`. Changing `sg.EffectsQuality` alone cannot set `r.LocalFogVolume*` because those variables lack `ECVF_Scalability`.

| Preset | `sg.EffectsQuality` | Volumetric Fog | Grid Resolution / Filtering | Local Fog Max/Tile | Niagara Volume Fog |
| :--- | :---: | :---: | :--- | :---: | :---: |
| **LOW** | `0` | Disabled (`r.VolumetricFog=0`) | — | `8` | Hidden / Disabled |
| **MEDIUM** | `1` | Enabled (`10000 cm`) | `GridPixelSize=16`, `GridSizeZ=64`, Trilinear | `16` | Hidden / Disabled |
| **HIGH** | `2` | Enabled (`15000 cm`) | `GridPixelSize=8`, `GridSizeZ=128`, Trilinear | `24` | Active (`180 m` cull) |
| **EPIC** | `3` | Enabled (`16000 cm`) | `GridPixelSize=8`, `GridSizeZ=128`, Bicubic (`Filtering.Quality=1`), `HistoryMissSupersampleCount=6` | `32` | Active (`180 m` cull) |

---

## 4. World Partition & Performance Verification (PIE, HIGH Preset)

All 19 `BP_MontanaFogZone` actors and 6 `MontanaNiagaraFog_*` actors on `L_HuntReserve_2500` are marked `bIsSpatiallyLoaded = True` under Outliner folder `Atmosphere/MontanaFog`, while `BP_MontanaFogController` and `ValleyMist_HeightFog` remain always-loaded (`bIsSpatiallyLoaded = False`).

Measured in Play In Editor (`1967×1103` with DLSS, `HIGH` preset):
- **Frame time:** `16.67 ms` (60 FPS locked)
- **Total GPU:** `14.11 ms` | **GameThread:** `11.52 ms` | **RenderThread:** `15.17 ms` | **RHI:** `4.76 ms`
- **Volumetric Fog (`ComputeVolumetricFog`, incl. voxelized Local Fog Volumes & Niagara Volume particles):** `0.519 ms`
- **Height Fog + Local Fog Volumes (`ExponentialHeightFog`):** `0.163 ms`
- **Niagara GPU dispatch (`NiagaraGpuComputeDispatch`):** `0.073 ms`
- **Volumetric Clouds + Beer Shadow Map:** `0.183 ms`
- **`BP_MontanaFogController` Tick enabled:** `False` (`0.00 ms` CPU)

> **Note on Packaged Development Build:** Runtime performance was profiled in Unreal Editor PIE; testing in a standalone packaged Development build was not executed in this session and should be verified on the target build pipeline once packaging is run.
