# VEILPOINT — Aden geographic & architectural reference (owner-approved, 2026-11-07)

Aden, southern Yemen, provides civilian geography and architecture references
for the island, with circa 2015 imagery and records where available. Cite the
source and observation date when using a district name, building form or
landscape feature. [UNESCO historic city entry](https://whc.unesco.org/en/tentativelists/6858/) · [World Bank district map](https://documents1.worldbank.org/curated/en/178151468340853860/pdf/687890ESW0P077075230Aden0CDS0090908.pdf)

The [Aden island open-world standard](ADEN_ISLAND_OPEN_WORLD.md) sets
the **100 km²** map target and **1:1** scale within the selected areas.
The combined island boundary and connections are authored. The 350m offline
demo is a separate test site.

**Data & safety:** publicly licensed, date-provenanced civil geography, topography, shorelines and streets can inform the visual city. No real-time conflict intelligence, protected/restricted building internals, current checkpoint layout or tactical operational site placement; fictionalize such locations. Collect attribution/ODbL/Copernicus notices and verify rights before import. Validate the native island in Unreal with the production terrain, assets and streaming configuration.

**Decision:** Real-world geographical, urban and architectural fidelity is required. Do not substitute a generic sand-desert map, random box-city, or undifferentiated Middle Eastern architecture for researched Aden landscapes. The earlier browser terrain and the original UE5 port blockout are prototype references. For native geographic coverage and limitations, see the registered source build below.

## Non-negotiable world-building reference

- **Natural shape:** A coastal city against rugged volcanic landforms; Crater's historic low urban basin is bounded by higher rocky ridges. Protected bays, lower waterfront strips, the bay-facing harbor and flatter sandy areas are different landforms. Preserve their relative character and actual scale relationships using documented non-sensitive elevation/topography.
- **Historic urban fabric:** Contrast Crater's older, tightly built mixed commercial/residential environment with Ma'alla and Tawahi coastal urban strips, later extensions and flatter peripheral districts. Derive street character, neighborhood density, rooflines and mixed-use frontages from **dated, licensed** historical sources; do not clone one generic building repeatedly.
- **Buildings and surfaces:** Model Aden-appropriate plaster/concrete and masonry facades, flat roofs, weathering, shopfronts, residential courtyard configurations where documented, and harbor-facing commercial/warehouse structures. Only include specific structural forms when reference evidence supports them.
- **Grounding in human life:** Civilian neighborhoods remain homes and workplaces, not empty combat props. Distinguish ordinary wear, coastal salt exposure, ageing and *documented historical* war damage. Do not randomly destroy every building or attribute fictional crimes to any real community.
- **World consistency:** Hills, shoreline, street gradients, district silhouettes, ground elevations, building footprints, visible geometry and traversable collision must agree. Browser demo and native UE5 can differ in visual complexity, not in fundamental physical credibility.
- **No hidden gameplay advantage:** A geographic reference is for environmental fidelity, not a source of real-world military targeting, current facility layouts, tactical routes, live unit positions or vulnerable infrastructure details. Fictionalize any such sensitive operational placement and all engagements.

## Reference hierarchy and temporal control

1. **NASA Earth Observatory (2016), Port of Aden, Yemen:** visible extinct volcanic landform, sandy spit, bay and harbor relationship. https://science.nasa.gov/earth/earth-observatory/port-of-aden-yemen-88574/
2. **UNESCO World Heritage Centre (2025), Historic City of Aden, Yemen (Tentative List):** historic volcanic crater city and culturally diverse built heritage. This is a *2025 descriptive source*, not independent proof of 2015 building condition. https://whc.unesco.org/en/tentativelists/6858/
3. **World Bank (2020), Updated Dynamic Needs Assessment for Yemen:** explicit **March 2015 baseline** and assessment of conflict-related urban/infrastructure damage, including Aden. Do not extrapolate nationwide percentages to individual neighborhoods or buildings. https://www.worldbank.org/en/brief/2020/12/15/updated-dynamic-needs-assessment-for-yemen
4. **JICA historical urban/physical setting assessment:** district geography (Ma'alla, Tawahi, Crater, Khormaksar) and coastal/mountain differences. Independently validate publication year and use historical context only. https://openjicareport.jica.go.jp/pdf/10834695.pdf

Historical details and 2015-era city state must be cross-checked rather than inferred from undated modern images. Every imported dataset, reference photo, height model, map extract and texture requires a provenance record (author/provider, observation date, acquisition date, license, modification and intended in-game use). Research images are **not** licensed game textures by default.

## Deliverables and acceptance, in priority order

1. **World reference board:** dated overview of geology/shoreline; three different civilian neighborhood architecture profiles; separate commercial harbor and inland-slope references. Clearly mark facts versus fictional composition.
2. **Heightfield prototype:** non-sensitive, legitimately sourced elevation and coastal outline compared with reference images, with scale/elevation units, cliff gradients, navigable street slopes and reproducible import notes; no detailed active-conflict site replicas.
3. **District graybox:** at least one compact but coherent playable historic urban block, one shore-facing commercial block, one terrain transition; collision, exits and pedestrian paths align with visible real-scale structures.
4. **Native graphics pass:** original/licensed materials and models, weathered realistic surfaces, light/sky and scalable draw distance; test on Windows hardware. Preserve the 60 Hz simulation, PC controls and existing save semantics.
5. **Acceptance evidence:** dated-source comparison images and human PC traversal screenshots; explicit scene-scale collision audit; actual UE5 editor compile/package evidence; RTX 3070 / QHD 2560×1440 / 16GB RAM measurement, with 165 Hz *display capability* not asserted as a verified FPS.
6. **Historical review:** independent factual and cultural review, including everyday civic detail, meaningful civilian agency and non-graphic, respectful representation.

**Native coverage:** The registered source build documents available 1:1 terrain, civilian roads and building outlines. The district names of future scenes must follow their actual locations inside that coverage. [Aden public source build](ADEN_PUBLIC_SOURCE_BUILD.md)
