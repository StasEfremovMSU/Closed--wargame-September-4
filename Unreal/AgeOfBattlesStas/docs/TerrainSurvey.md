# Визуальная карта сражения

Каждый тип местности использует собственную цветовую подложку. Карта выбирается по ключу рельефа в пресете, поэтому одна и та же земля видна на расстановке, марше и в бою. Тактическая карта определяет высоты, препятствия, переправы, проходимость и видимость. Отрисовка использует цветовую подложку, материал рельефа и геометрию дорог, укреплений и декора.

## Данные для новой карты

1. Сначала задаём размеры поля, рельеф и положение объектов, от которых зависят правила боя. Эти данные берём из сценария.
2. Рисуем или генерируем цветовую карту сверху в пропорциях игрового поля. Наносим границы пашни, стерню и пятна луга. Оставляем освещение Unreal и используем координаты поля для привязки изображения.
3. Для ближнего вида накладываем повторяемую фактуру. У неё собственный масштаб в метрах, поэтому размер травы и комьев земли сохраняется при смене размера карты.
4. Расставляем дороги, рощи и здания по координатам. Декорации за границей боя получают высоту поверхности. Для объектов, по которым бойцы должны ходить или которые влияют на видимость, задаём свойства в тактической карте.
5. Проверяем карту с высоты и от лица офицера. Общий материал `M_RegimentMappedGround` получает подложку `T_Survey_<ключ карты>_Albedo` и мелкую фактуру с постоянным масштабом в метрах. Для Бородина используется отдельный материал `M_RegimentSurvey` с оформлением берегов.

`BakeRegimentSurveyAtlases.py` запекает все 46 подложек в 4096 × 2048. Команда `battle_cli survey-layout` экспортирует высоты, лес, влажную почву, пашню, дороги и воду из той же геометрии, которой пользуется игра. На дальнем плане читаются отдельные участки пашни с узкими межами, тёмные рощи и открытые луга. На ближнем плане запечённая фактура добавляет зерно грунта и стерни. Крутые склоны получают рисунок камня, а лёд Чудского озера — снежные наносы и тонкие линии излома. На Ватерлоо дорожный материал показывает колеи, утрамбованный грунт и траву между колёсными следами. Цветовые карты передают ориентиры и характер местности по данным сценариев.

Генератор использует NumPy и Pillow, фиксирует зерно по ключу карты и сверяет перечень с каталогом. Перед запеканием нужно собрать цель `battle_cli`. Путь к ней передаётся через `--battle-cli`.

```powershell
python Unreal/AgeOfBattlesStas/Scripts/BakeRegimentSurveyAtlases.py --battle-cli BattleCore/out/build/ue-msvc/Release/battle_cli.exe
```

`PrepareRegimentMappedGround.py` импортирует подложки из `SourceAssets/Terrain/SurveyMaps` и обновляет оба материала в Unreal Editor. Импорт проверяет разрешение и использует mip-уровни с умеренным повышением резкости. Ближняя и средняя фактуры используют два масштаба в метрах. Переход снега в лёд на Чудском озере рисуется на той же поверхности с извилистым берегом. В Фермопилах единый материал соединяет каменный склон, влажный берег и море поверх тактической геометрии. Речное русло, берега и броды рисуются на общей поверхности. Мосты, дороги, кусты, камни и укрепления используют отдельную геометрию.

На Алезии прежняя поверхность показывала условный ров как полосу болотной земли, а профиль длинного вала строился вдоль его оси. Теперь на внешней линии видны углубление рва, поперечный откос и деревянная палисада. Проходы для прорыва остаются открытыми. На флангах и склонах добавлены рощи. Ориентиры для художественной реконструкции — [план местности MuséoParc Alésia](https://alesia.com/parcours-decouverte/) и [модель осады Musée d’Archéologie nationale](https://musee-archeologienationale.fr/sites/archeonat/files/documents/Activit%C3%A9s%20SALLES%20GAULOISES.pdf).

Общий генератор соединяет соседние участки дороги в одну полосу со сглаженными поворотами. Это убирает ступень на гребневой дороге Вахау. Контур берега изгибается в пределах отдельной визуальной сетки. Положение, ширина и укрытия в расчёте боя берутся из тактических областей. На Азенкуре запечённые сельскохозяйственные участки читаются по тону и фактуре грунта без повторяющихся рядов.

Бородино использует исходную живописную композицию и дополнительные слои стерни и грунта, запечённые в `SurveyMaps/T_Survey_Borodino_Albedo.png`. `PrepareRegimentSurveyMaterials.py` импортирует эту подложку для отдельного материала Бородина. Если ресурс временно недоступен, поле отображается со встроенной процедурной палитрой.

## Проверка облачных теней

На Вахау поставьте неподвижную камеру в `(-9500, 3800, 10000)` и направьте её на `(2500, 1400, 0)` при угле обзора 58°. Координаты в сантиметрах относительно центра поля. На Бородине повторите проверку с той же позиции. На каждой сборке снимите 20–30 секунд с одинаковой экспозицией. Сверьте, насколько меняется яркость одного открытого участка луга при проходе мягкой тени и сохраняется ли средняя яркость поля за несколько кадров.

Материалы `M_RegimentSkyDome` и `M_RegimentCloudShadow` используют общую процедурную маску `T_RegimentCloudDensity` из `/Game/Battle/Materials/Terrain`. Она хранит линейную плотность в одном канале, повторяется по обеим осям и имеет mip-уровни. Небо проецирует маску стереографически, а тени движутся в координатах поля со скоростью около 3 м/с. Среднее перекрытие прямого света до применения силы тени составляет около 27%.

Для повторной генерации запустите в Unreal Editor скрипты `PrepareRegimentSky.py` и `PrepareRegimentCloudShadow.py`. Оба при необходимости запекают маску через `RegimentCloudDensity.py`. Для проверки распределения по направлениям, высотам и участкам поля используются семь моментов времени и все профили неба. Проверка требует NumPy и Pillow.

```powershell
python Scripts/RegimentCloudDensity.py cloud-density.png
python Scripts/CheckRegimentCloudCoverage.py cloud-density.png
```

Автотест `RegimentBattle.Presentation.BattlefieldDaylight` сверяет силу проекции, средний прямой свет и заполняющий свет.

## Подложка Сэкигахары

`T_Survey_Sekigahara_Original.png` получена встроенным ImageGen. Задание для рисунка включало вертикальный вид долины, открытую центральную полосу, мозаику убранных рисовых полей, лесную землю у склонов и приглушённую осеннюю палитру. Запекание совмещает рисунок с высотами и зонами сценария. Дороги и деревья отрисовываются геометрией. Переход к предгорьям за игровым полем задаёт `ValleyLandscape`.

Для сверки ориентиров Сэкигахары и Ватерлоо использованы материалы [Музея поля Сэкигахары](https://sekigahara.pref.gifu.lg.jp/en/tour/course-sekigahara/) и [Rijksmuseum](https://www.rijksmuseum.nl/en/collection/object/Kaart-van-de-slagen-bij-Waterloo-1815--69693ebbd115882ae92b188904994ace).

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
