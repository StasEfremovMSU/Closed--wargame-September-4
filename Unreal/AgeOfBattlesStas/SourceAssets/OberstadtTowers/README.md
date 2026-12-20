# Башни Оберштадта

Комплект включает квадратную башню с открытой боевой площадкой и круглую башню с крытой верхней галереей. Карта [OberstadtTowers](../../Plugins/BattleScenery/Content/Maps/OberstadtTowers.umap) показывает обе конструкции на скальном выступе с куртинами из AntiqueFortress.

[Общий вид](Previews/Overview.png) · [Боевая площадка](Previews/Keep.png)

## Модули в Unreal

Все меши находятся в `/BattleScenery/Meshes/Oberstadt`. Единицы Unreal — сантиметры. Опорная точка каждого меша находится в центре основания на локальной отметке `Z = 0`.

| Меш | Установка и размеры |
|---|---|
| `FortKeepQuarter` | Четверть квадратной башни. Номинальная ячейка 500 × 500 см. Наружные стороны обращены в локальные `+X` и `−Y`. |
| `FortKeep2x2` | Цельная башня с таким же внешним контуром и площадкой, как у сборки из четырёх четвертей. Номинальное основание 1000 × 1000 см. Площадка на `Z = 1718`, верх зубцов на `Z = 1823,5`. Венец выступает на 43 см с каждой стороны. |
| `FortRoundBlind` | Круглый ствол радиусом 240 см без проёмов в нижней части. Пол галереи на `Z = 1700`, вершина шпиля на `Z = 2165`. В галерее десять проёмов, позиции для гарнизона заданы сокетами `Soldier01`–`Soldier04`. |

Для сборки квадратной башни прибавьте к её мировому центру указанные смещения. Все четыре экземпляра должны иметь общую отметку `Z` и единичный масштаб.

| Четверть | ΔX, см | ΔY, см | Yaw |
|---|---:|---:|---:|
| 1 | +250 | −250 | 0° |
| 2 | +250 | +250 | 90° |
| 3 | −250 | +250 | 180° |
| 4 | −250 | −250 | 270° |

Чтобы понизить башню, сместите её целиком по `Z` в диапазоне от 0 до −960 см. На демонстрационной карте у цельной квадратной башни `Z = −960`, поэтому площадка находится на мировой отметке 758 см. У пониженной круглой башни `Z = −480`, поэтому пол галереи находится на отметке 1220 см, а шпиль — на 1685 см. Для присоединения стены к пониженной квадратной башне подведите торец к телу башни ниже венца. На карте для этого использована низкая секция `FortWall`.

Коллизия совпадает с геометрией мешей и сохраняет непрерывную площадку, глухой круглый ствол и открытые проёмы галереи. Материалы камня, дерева и металла взяты из AntiqueFortress, сланец — из RoyalCastle. На карте четыре четверти можно выбрать через папку `Fortress/Assembled keep`. Камера `Fortress overview` показывает всю постройку.

## Исходники и проверка

Редактируемая библиотека находится в [OberstadtTowers.blend](OberstadtTowers.blend), экспортированные модули — в [Models](Models/). Запускайте команды PowerShell из каталога `Unreal/AgeOfBattlesStas`. Для пересборки укажите локальные пути к Blender 3.0.1 и Unreal Editor 5.8.

```powershell
$blender = 'C:/Program Files/Blender Foundation/Blender 3.0/blender.exe'
$editor = 'D:/EpicGameLauncher/UE_5.8/Engine/Binaries/Win64/UnrealEditor-Cmd.exe'
$kit = (Resolve-Path 'SourceAssets/OberstadtTowers').Path
$project = (Resolve-Path 'AgeOfBattlesStas.uproject').Path

& $blender -b --python-exit-code 1 -P "$kit/Source/build.py"
& $blender -b "$kit/OberstadtTowers.blend" --python-exit-code 1 -P "$kit/Source/check_towers.py"
& $blender -b --python-exit-code 1 -P "$kit/Source/check_towers.py" -- --fbx

& $editor $project -EnablePlugins=PythonScriptPlugin -run=pythonscript "-script=$kit/Source/import_unreal.py" -unattended -nop4 -NullRHI
& $editor $project -EnablePlugins=PythonScriptPlugin -run=pythonscript "-script=$kit/Source/check_unreal.py" -unattended -nop4 -NullRHI
```

Для импорта нужен плагин BattleScenery с установленными материалами и мешами AntiqueFortress и RoyalCastle. Флаг `-EnablePlugins=PythonScriptPlugin` включает поддержку Python для запуска команд. Импорт пересохраняет три меша комплекта и карту OberstadtTowers. Второй запуск открывает карту с диска и проверяет габариты, материалы, сокеты, положение башен, проходы по двум осям площадок, коллизию круглых стволов и проёмы галерей.

После пересборки с `-NullRHI` режим Play использует камеру `Fortress overview`. Чтобы восстановить этот ракурс при открытии карты в редакторе, включите `Pilot` для камеры в Outliner, выйдите из режима пилотирования и сохраните карту.
