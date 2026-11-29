# Визуальная карта сражения

Бородино — первый сценарий с отдельной рисованной подложкой. Тактическая карта определяет высоты, препятствия, переправы, проходимость и видимость. Подложка определяет цвет земли. Дороги, вода, редут и объёмные декорации накладываются отдельными слоями.

## Данные для новой карты

1. Сначала задаём размеры поля, рельеф и положение объектов, от которых зависят правила боя. Эти данные берём из сценария.
2. Рисуем или генерируем цветовую карту сверху в пропорциях игрового поля. Наносим границы пашни, стерню и пятна луга. Оставляем освещение Unreal и используем координаты поля для привязки изображения.
3. Для ближнего вида накладываем повторяемую фактуру. У неё собственный масштаб в метрах, поэтому размер травы и комьев земли сохраняется при смене размера карты.
4. Расставляем дороги, рощи и здания по координатам. Декорации за границей боя получают высоту поверхности. Для объектов, по которым бойцы должны ходить или которые влияют на видимость, задаём свойства в тактической карте.
5. Проверяем карту с высоты и от лица офицера. Для нового поля подключаем его подложку как параметр `SurveyAtlas` в экземпляре общего материала `M_RegimentSurvey` и указываем экземпляр в `SurveyRecipe` в `RegimentMarchBoard.cpp`.

`PrepareRegimentSurveyMaterials.py` импортирует PNG из `SourceAssets/Terrain`. Unreal сохраняет mip-уровни и использует сгенерированные текстуры в игре. Если материал поля недоступен, Бородино использует процедурную поверхность.

## Исходники Бородина

Обе текстуры получены встроенным ImageGen. Они сохранены в `SourceAssets/Terrain` вместе с исходными пикселями.

### T_Survey_Borodino_Albedo.png

```text
Use case: stylized-concept. Create a game-ready diffuse color texture for the ground of a stylized historical 3D battle game, early autumn agricultural countryside near Borodino. This is the surface artwork only, seen perfectly orthographic straight down from directly overhead, flat and full bleed, no depth camera angle, no lighting direction, no horizon. Landscape aspect ratio 3:2. Layout: a connected, subdued gold-olive grassland matrix with small irregular hay stubble and ploughed fields nested into its edges and middle distance; contiguous fields with different subtle furrow directions, broken edge vegetation, and small organic grass variations. At the center, leave a broad unobstructed softly mottled grass and pale stubble transition suitable for an earthwork scene, no stylized polygon color blocks. Visible but gentle dry ochre, umber and olive soils, realistic close-up mottling and fine striations, elegant painterly miniatures strategy game surface, in muted golden autumn color. The whole image is an unlit diffuse albedo texture for offline UV projection with detail on all scales. Absolutely no trees, houses, fences, figures, words, lettering, symbols, rivers, hedges, major roads, terrain shadows, geographic icons, edge border, presentation mockup, sky, objects or HUD. No isolated pure black or pure white. Show only the ground color and texture, clean orthophoto-style field pattern. Fill the canvas.
```

### T_Survey_DryGrassDetail.png

```text
Use case: stylized-concept. Produce one seamless tileable game-ready diffuse albedo texture, square, straight-down perfectly orthographic macro photo of dry late-summer grass stubble with sparse dark olive grass blades, short wheat straw fragments and exposed fine-grained tan/ochre soil, filled uniformly all the way to all four edges. Designed as a 4-meter surface texture, not a landscape or an aerial map; even density with small-scale natural variation, no dominant tuft or bare blotch larger than a hand, no tree or object, no edge, no border, no horizon, no lighting direction, no cast shadows, no vegetation silhouette, no large repeating or geometric features. Softly painterly yet finely resolved, restrained non-saturated gold and olive small details, suitable for an environmental 3D map at foot soldier height, seamless left to right and top to bottom. Full canvas is just the texture.
```
