# BANNERS OF REALMS · Знамёна миров

В этой папке находится проект **Wargames Realms: BOR** (БОР) на Unreal Engine. Исходники симуляции лежат в [BattleCore](../../BattleCore). Тестовая Windows-сборка доступна на [WargamesRealms](https://wargamesrealms.ru/ageofbattles/).

Правила подсчёта личного вклада описаны в [справке об итогах боя](docs/officer-results.md).

## Сборка для Windows

Понадобятся Unreal Engine 5.8, Visual Studio 2022 с компонентами C++ и CMake. Из корня репозитория соберите обе библиотеки BattleCore:

```powershell
cmake -S BattleCore -B BattleCore/out/build/ue-msvc -G 'Visual Studio 17 2022' -A x64
cmake --build BattleCore/out/build/ue-msvc --config Release --target battle_core battle_io
```

Откройте `AgeOfBattlesStas.uproject` и запустите `/Game/Battle/Maps/RegimentField`. Для моделей на текстурном атласе добавьте через Fab пакет **Free LOWPO | Mercenary Company | Low Poly Characters & Weapons**. Ожидаемый путь пакета — `Content/Fab/Free_LOWPO__Mercenary_Company___Low_Poly_Characters___Weapons`. Пакеты сторонних авторов устанавливаются отдельно.

## Экспериментальный ИИ командиров групп

Ярлык «BANNERS OF REALMS — тест ИИ командиров» в меню «Пуск» запускает игру с `-RegimentCandidateGroupAI`. Этот режим выбирает дообученные на RTX 3070 веса командира группы: для Наполеоновских войн используется цикл 110, для остальных исторических эпох — цикл 120. Запуск через основной ярлык использует обычные настройки эпохи.

Флаг запуска `-RegimentExperimentalGroupAI` включает модель V3 из `Content/Battle/GroupPolicies/ExperimentalV3.bmlp` в тактических миссиях. Для выбора другого файла используйте `-RegimentGroupPolicy="C:\path\to\policy.bmlp"`. При обычном запуске действуют штатные правила. Флаг `-RegimentTrace` сохраняет запись боя с точной версией модели и настройкой удержания приказов.

## Лендинг

Исходники лежат в `Landing`. Команда `npm run build` генерирует `Landing/dist`. Для выпуска передайте текущий коммит в переменной `AOB_RELEASE_COMMIT` и разместите установщик из `release.json` рядом с `index.html`. Предыдущий установщик остаётся доступен по своей прямой ссылке.
