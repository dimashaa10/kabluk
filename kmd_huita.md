# KMD-модели: формат, загрузка и руководство по реализации в другом движке

> Документ для разработчика/агента, который должен реализовать чтение и поддержку `.kmd` вне Kabluk. Название файла намеренно сохранено как запрошено. Описание сверено с текущими исходниками Kabluk: `Quake/gl_model.c`, `Quake/gl_model.h`, `Quake/r_alias.c`, `Quake/gl_mesh.c` и Blender-аддоном `Tools/blender/kabluk_model_io/`.
>
> KMD — развивающееся расширение семейства Quake MDL, а не один неизменный стандарт. Для совместимой реализации сначала поддержать базовый KMD v3 и актуальные блоки `SKL7`; старые варианты `SKL1`…`SKL6` описаны отдельно. Не путать KMD с обычным IDPO MDL v6: внешне заголовок похож, но skin/frame payload имеет другой тип данных.

## 1. Что представляет собой KMD

`.kmd` хранит одну alias-модель: геометрию с UV и треугольниками, один или несколько 24/32-битных skin-изображений, vertex-анимацию либо bind mesh + skeletal-анимацию. Дополнительные данные могут включать per-skin chrome/reflection masks, tangent-space normal map и skeletal extension.

Файл самодостаточен для base skin и встроенных карт/масок. Kabluk может дополнительно искать внешние chrome/reflection environment textures; они не заменяют карты-маски внутри модели. KMD normal map в текущем формате встроена в файл.

Модель следует читать с проверкой границ каждого блока. В Kabluk все базовые целые числа и float — little-endian, float — IEEE-754 binary32. Строки расширения — UTF-8 там, где явно указано. Числовые enum/flags — 32-битные signed int в потоке, если не указано иначе.

## 2. Базовый заголовок

Поля идут подряд, без выравнивающих padding-байтов. Размер заголовка KMD — 84 байта.

| Поле | Тип | Значение / смысл |
|---|---:|---|
| `ident` | 4 bytes | ASCII `KMD` + NUL: `4B 4D 44 00` |
| `version` | int32 | Актуальная версия — `3`; текущий Kabluk loader отвергает KMD с другой версией |
| `scale[3]` | float32 × 3 | Покомпонентный масштаб вершины |
| `scale_origin[3]` | float32 × 3 | Смещение после применения `scale` |
| `boundingradius` | float32 | Радиус bounds модели |
| `eyeposition[3]` | float32 × 3 | Eye position модели |
| `numskins` | int32 | Число верхнеуровневых skin records |
| `skinwidth` | int32 | Ширина каждого skin и каждого inline auxiliary map, в пикселях |
| `skinheight` | int32 | Высота |
| `numverts` | int32 | Число вершин в общей таблице геометрии |
| `numtris` | int32 | Число треугольников |
| `numframes` | int32 | Число логических кадров. Для skeletal KMD это число skeletal poses |
| `synctype` | int32 | `0` synchronized, `1` random phase (унаследовано от MDL) |
| `flags` | int32 | Флаги модели; bit 30 (`1 << 30`) в Kabluk обозначает skeletal layout |
| `size` | float32 | Дополнительная legacy-метаинформация размера модели |

`flags` и `size` есть у KMD, несмотря на то, что идентификатор — не `IDPO`. Для чтения KMD заголовка нельзя применять правила базового MDL v3 буквально.

### 2.1 Координаты

В vertex KMD записаны float-координаты в нормализованной модели системе. При обычной vertex модели восстановление координаты в пространстве модели:

```text
position[i] = stored_position[i] * scale[i] + scale_origin[i]
```

Blender exporter преобразует мировую координату в хранимую как `(world_position - scale_origin) / scale` (с защитой от нулевого компонента scale). Для skeletal экспорта mesh и armature object transform запекаются согласованно в модельное пространство. Не применять преобразование дважды.

Для самостоятельного движка разумно при чтении сразу преобразовать позиции в модельное пространство и сохранить identity scale/origin либо сохранить параметры и применять их единообразно к mesh, bounds, bone rest matrices и collision representation.

## 3. Порядок блоков файла

После заголовка данные следуют строго в таком порядке:

1. `numskins` skin records.
2. Для KMD v2/v3 — `numskins` auxiliary-texture flag words и payload соответствующих карт.
3. `numverts` texture-coordinate records.
4. `numtris` triangle records.
5. На диске frame records: обычная vertex-анимация имеет `numframes`; skeletal layout с `flags & (1<<30)` имеет **ровно один физический bind frame**.
6. Опциональное skeletal extension, начинающееся с четырёх байтов `SKLx`. В текущем KMD exporter пишется `SKL7`.

Нет центральной таблицы offsets: блоки необходимо последовательно разобрать, учитывая длины переменных записей.

## 4. Skins и текстуры

### 4.1 Skin record

Один skin начинается с `type: int32`:

- `0` — одиночный skin: далее непосредственно пиксельная запись;
- ненулевое значение (в данном формате ожидается `1`) — группа skin-анимации: далее `count: int32`, затем `count` float32 интервалов, затем `count` вложенных pixel records.

Для KMD pixel record имеет вид:

```text
channels: int32    // 3 (RGB) или 4 (RGBA)
pixels: byte[skinwidth * skinheight * channels]
```

В KMD каждый кадр skin group имеет свой `channels` и пиксели. Пиксели — строки сверху вниз, слева направо, interleaved RGB(A). Значения — unsigned 8-bit. Не индексированная палитра и не Quake palette. Blender экспортирует RGBA для обычного KMD skin, но reader должен принимать и 3-channel RGB.

У texture group времена — интервалы из файла, как в MDL: используйте их для циклического выбора варианта skin, отдельно от анимации геометрии. Нулевые/отрицательные или не возрастающие интервалы лучше считать ошибочными или нормализовать безопасно; текущий Kabluk loader проверяет длины, но в этой части исторические MDL-совместимые данные не являются строгим новым протоколом.

### 4.2 UV coordinates и triangle records

Каждый ST vertex (12 bytes):

```text
onseam: int32
s:      int32
 t:     int32
```

`onseam` — MDL seam flag. `s,t` заданы в пикселях относительно skin dimensions, не нормализованы. Для GPU обычно:

```text
u = s / skinwidth
v = t / skinheight
```

Следует согласовать вертикальное направление V с декодированием изображения и texture upload. Blender images и KMD storage используют противоположное направление строк в части импорт/export conversion; проверьте orientation на checker/UV test asset.

Каждый треугольник (16 bytes):

```text
facesfront: int32
vertex_index[3]: int32 × 3
```

`facesfront` — 0/1 и влияет на MDL seam correction. Для seam vertices задней стороны в MDL применяется стандартная половинная текстурная коррекция `s` (`onseam` + `facesfront`); повторить корректировку по алгоритму MDL renderer либо запечь итоговые UV для каждого triangle corner. Vertex index должен быть в `[0, numverts)`.

Одна таблица ST-координат привязана к индексам вершин. Если в целевом движке один vertex разделяется на несколько UV islands, vertex layout надо дублировать на углах/границах UV seam при создании GPU mesh.

## 5. Inline effect masks и normal map

После всех skin image payloads идут auxiliary data, по одному набору на каждый верхнеуровневый skin. В текущем Kabluk writer/loader это блок KMD версии 2 и выше; v3 его использует.

Для каждого `i`:

```text
aux_flags: int32
[chrome RGBA bytes, если aux_flags & 1]
[reflection RGBA bytes, если aux_flags & 2]
[normal map RGBA bytes, если aux_flags & 4]
```

Фиксированный размер каждой присутствующей карты: `skinwidth * skinheight * 4` bytes. Payload в порядке R,G,B,A для пикселей сверху вниз. Если несколько bits включены, payload идут именно в порядке chrome → reflection → normal. Другие bits сейчас неизвестны и должны приводить к сообщению о неподдерживаемой версии/флагах, а не к продолжению разбора со сдвинутым offset.

Назначение bits:

| Bit | Маска | Значение |
|---:|---:|---|
| 0 | `1` | Chrome UV mask |
| 1 | `2` | Reflection UV mask |
| 2 | `4` | Tangent-space normal map |

Chrome/reflection masks — не самостоятельные environment maps. Это per-pixel маски, обычно красный канал задаёт интенсивность эффекта. Для chrome Kabluk может использовать внешнюю environment texture (например, `chrome` в каталоге модели); reflection environment загружается отдельным путём. Если inline mask отсутствует, старый Kabluk loader может искать совместимые внешние mask images по историческим именам.

Normal map — tangent-space RGB: преобразуйте sample из `[0,255]` в `[-1,1]` (`n = rgb/127.5 - 1`), normalize и примените к tangent frame модели. Alpha в текущем alias shader не используется для направления нормали. Для normal maps нужно выключить sRGB/color management при загрузке (linear/non-color), иначе вектор исказится. Ожидается, что её размер совпадает с skin. В Blender нормальная карта назначается в настройках материала `Kabluk KMD Effect Masks`; exporter использует её как per-skin texture data. Один normal map на верхнеуровневый skin в текущей сериализации; skin-group subframes не имеют отдельных флагов auxiliary maps.

### 5.1 Совместимость normal mapping

KMD не хранит tangent/bitangent vertex attributes. Целевой движок должен построить tangent frame на основе triangle positions и UV (например, MikkTSpace) и корректно разорвать вершины там, где UV/handedness/normals отличаются. При skeletal deformation tangent и normal преобразуются skinning matrix; tangent затем ортогонализуется к нормали, handedness сохраняется. Не восстанавливать tangent из только интерполированной normal без UV derivative или заранее вычисленного tangent — при UV seams/mirrored UV это неверно.

В текущем Kabluk alias fragment shader строит tangent frame из экранных производных позиции и UV через `dFdx/dFdy` для каждого фрагмента, на позиции после vertex/skinning transform; BSP использует собственный bump mapping pipeline. Другому движку предпочтительно строить устойчивые per-vertex tangents при загрузке и skinning-ить TBN, если его GLSL/API не гарантирует derivatives или нужны корректные mirrored islands.

Normal map должна влиять на diffuse lighting после получения базового освещения. Не заменять normal map цветовой картой и не менять alpha test/base skin logic. Без auxiliary bit 4 или при выключенном bump mapping модель должна рендериться как обычная.

## 6. Вершинная анимация и frame records

Перед каждым frame payload стоит `type: int32`:

- `0` — одиночный frame;
- `1` — группа кадров.

Для KMD все vertex coordinates — float32, не `trivertx` byte coordinates. Каждый KMD vertex — 13 bytes:

```text
x, y, z: float32 × 3
normal_index: uint8
```

`normal_index` выбирает элемент из классической таблицы 162 Quake vertex normals. Значение вне `[0,161]` должно безопасно обрабатываться как default normal/ошибка. Схематично обычный одиночный frame:

```text
frame_type = 0: int32
bbox_min: 4 bytes (xyz bytes + legacy unused byte)
bbox_max: 4 bytes
name: 16 bytes (NUL padded/truncated)
vertices: numverts × (3 float32 + uint8)
```

Bounds остаются packed byte bounds в legacy layout, хотя coordinates в KMD frames float. Используйте их как грубые frame bounds только если они корректно рассчитаны/декодированы; для надежного culling пересчитайте bounds по float geometry.

Frame group (`type=1`) для геометрических анимаций:

```text
frame_type: int32 = 1
num_group_frames: int32
bbox_min: 4 bytes
bbox_max: 4 bytes
interval[num_group_frames]: float32 × N
N subframes:
    bbox_min: 4 bytes
    bbox_max: 4 bytes
    name: 16 bytes
    vertices: numverts × 13 bytes
```

Имена кадров — ограниченные 16-byte поля, не нуль-терминированы при заполнении всех байтов; читайте с безопасной обрезкой на NUL. Тип frame group и skin group — отдельные механизмы.

При обычной vertex animation `numframes` описывает логические MDL frames. Игровой код выбирает frame/pose по game frame index, выполняет interpolation между соседними frames, затем применяет entity transform. Сохраните имя/порядок кадров, поскольку QC/игровые диапазоны адресуют именно логические frame indices; не переупорядочивайте по имени.

## 7. Skeletal animation: SKL7

### 7.1 Включение skeletal layout

Актуальный Blender exporter ставит `flags` bit 30 (`1<<30`) для skeletal KMD. Если bit включён:

- `numframes` в заголовке — число логических bone poses/игровых кадров;
- на диске перед extension записан только один физический KMD frame — bind mesh;
- сразу после этого frame payload находится `SKL7`;
- движок обязан проверить наличие валидного skeletal extension. В Kabluk missing/неподдерживаемый `SKL5+` extension при этом flag — fatal format error.

Не интерпретируйте `numframes` как число физических frame blocks при этом bit. Это ключевое условие совместимости и причина, почему простой MDL reader без специальной ветви сдвинет offset.

### 7.2 Точная структура SKL7

Все числа ниже little-endian; матрицы сериализованы как 16 float32 в row-major порядке строк, как выдаёт Blender exporter.

```text
magic:              4 bytes = "SKL7"
bone_count:         int32

for bone in [0, bone_count):
    name_length:    int32
    name:           byte[name_length]   // UTF-8, без завершающего NUL
    parent_index:   int32               // -1 для root, иначе индекс bone
    head:           float32 × 3         // модельное пространство
    tail:           float32 × 3         // модельное пространство
    rest_matrix:    float32 × 16       // Blender object/world rest matrix row-major
    bone_flags:     int32               // editor metadata, см. ниже
    inherit_scale:  int32               // editor metadata enum

for vertex in [0, numverts):
    influence_count: int32
    for influence in [0, influence_count):
        bone_index: int32
        weight:     float32

pose_count:         int32
frame_interval:     float32             // секунды между соседними sample frames

for pose in [0, pose_count):
    for bone in [0, bone_count):
        basis_matrix: float32 × 16      // pose-local basis matrix, row-major
```

Проверки/лимиты Kabluk:

- движок принимает 1…256 bones; Blender exporter ограничивает skeleton 256 bones;
- каждый parent должен быть `-1` либо валидным индексом; exporter записывает parent index в порядке `armature.data.bones`;
- каждый vertex weight list привязан к индексу той же общей KMD vertex table, значит записей должно быть ровно `numverts`;
- `bone_index` каждого influence должен быть в диапазоне;
- weight неотрицательный и конечный; валидатору другого движка следует проверять NaN/Inf, сумму весов и лимиты до GPU upload;
- pose count должен соответствовать header `numframes` в SKL7;
- `frame_interval > 0` (Kabluk отвергает значения больше 10 секунд);
- pose содержит ровно `bone_count` матриц.

`bone_flags` bit definitions, записываемые Blender: bit 0 connected, bit 1 inherit rotation, bit 2 local location, bit 3 relative parent. Текущий Kabluk loader пропускает `bone_flags` и `inherit_scale` как editor metadata, а не использует для вычисления skinning. `inherit_scale` enum: `0 FULL`, `1 FIX_SHEAR`, `2 ALIGNED`, `3 AVERAGE`, `4 NONE`, `5 NONE_LEGACY`. Другой движок должен либо поддержать эти Blender-семантики при вычислении pose, либо документировать, что они игнорируются и проверять результат на rig с non-default inheritance.

`rest_matrix` сохраняет исходную глобальную rest matrix кости в модельном пространстве. Kabluk вычисляет inverse rest matrix. Для дочерней кости он получает local rest transform как inverse(parent_global_rest) × child_global_rest. Для pose basis строит конечную skin transform из local rest и pose basis с использованием parent hierarchy; затем vertex skinning использует inverse-bind/rest transform и текущую pose transform. Точные row/column convention должны быть согласованы с target math library: Kabluk использует 3×4 affine matrices и `R_ConcatTransforms`; transpose blindly нельзя.

Kabluk alias shader держит максимум 4 bone influences на vertex. SKL7 может хранить больше: loader сохраняет четыре наиболее сильных weight и renormalizes их сумму. Если список пуст/сумма ноль, движок назначает vertex к bone 0 с weight 1. Другой движок может поддержать произвольное число influences, но для визуального совпадения с Kabluk должен эмулировать top-4 + normalize.

### 7.3 Анимационный sampling и gameplay frames

Blender exporter позволяет выбрать 10, 30 или 60 FPS. Он вычисляет длительность сцены `(frame_end - frame_start) / scene_fps`, берёт `round(duration * target_fps)+1` samples, устанавливает subframe для дробных sample positions и записывает `frame_interval = 1/target_fps`. Для SKL7 каждый sample — набор basis matrices по всем bones.

В игровом движке skeletal модели анимационный frame index — logical pose index. Сохраняйте ranges/имена игровых sequence на этом уровне; не превращайте frame rate в разреженный список физических mesh frames. Kabluk задаёт каждому logical frame `firstpose=i`, `numposes=1`, `interval=frame_interval`. Если движку нужны clips, которые не входят в KMD payload как отдельная таблица, поставляйте их в QC/внешней game metadata; не выдумывайте frame names как достоверные source labels: SKL7 не сериализует имена logical poses.

### 7.4 Старые SKL версии

Blender reader распознаёт следующие формы, но это не значит, что текущий Kabluk runtime все их загружает:

| Magic | Bones | Rest matrix | bone flags + scale mode | Weights | Poses | FPS |
|---|---|---|---|---|---|---|
| `SKL1` | name, parent, head, tail | — | — | per vertex | нет | 0.1 s default |
| `SKL2` | как SKL1 | — | — | per vertex | TRS: location3 + quaternion4 + scale3 | 0.1 s |
| `SKL3` | как SKL1 | matrix16 | — | per vertex | matrix16 | 0.1 s |
| `SKL4` | как SKL3 | matrix16 | flags + inherit_scale | per vertex | matrix16 | 0.1 s |
| `SKL5` | как SKL4 | matrix16 | flags + inherit_scale | per vertex | basis16 | 0.1 s |
| `SKL6` | как SKL5 | matrix16 | flags + inherit_scale | per vertex | basis16 | serialized interval |
| `SKL7` | как SKL6 | matrix16 | flags + inherit_scale | per vertex | basis16 | serialized interval + logical frame count contract |

Текущий Kabluk `Mod_LoadKMDSkeleton` принимает только `SKL5`, `SKL6`, `SKL7`; он не реализует `SKL1`–`SKL4`. Loader требует `SKL5+` для skeletal KMD flag. KMD exporter текущей версии всегда пишет `SKL7`.

## 8. Как Kabluk загружает KMD

Функции/точки входа для адаптации:

- `Mod_LoadAliasModel` (`Quake/gl_model.c`) распознаёт `KMD\0`, проверяет версию 3, разбирает заголовок и выбирает KMD skin/frame readers.
- `Mod_LoadKMDAllSkins` разбирает inline skins и flags/карт payload, создаёт GL textures и отдаёт следующий offset.
- KMD frame paths (`Mod_LoadAliasFrame`, `Mod_LoadAliasGroup`) читают float-вершины и legacy normal index; проверяют длины payload.
- `Mod_LoadKMDSkeleton` читает `SKL5`–`SKL7`, делает bounds checks, rest transforms, weights, poses и заполняет alias model pose structures.
- `GLMesh_*` / `gl_mesh.c` подготавливает alias geometry/VBOs.
- `r_alias.c` выбирает skin frame, обрабатывает interpolation/skinning и GLSL draw.

Последовательность для другого движка:

1. Проверить `ident`, `version`, finite значения заголовка, положительные размеры и безопасные произведения при подсчёте bytes.
2. Рассчитать физический frame count: 1 при KMD skeletal bit30, иначе logical `numframes`.
3. Загрузить skin groups в исходном порядке. Конвертировать 3/4 channel bytes в движковую texture; учитывать вертикальную ориентацию, alpha/transparency и фильтрацию.
4. Для KMD v2+ прочитать aux flags для каждого top-level skin и в указанном порядке потребить RGBA payload.
5. Загрузить UV table и triangles; валидировать индексы и seam flags.
6. Разобрать физические KMD frames (float xyz + uint8 normal index), frame groups/intervals или single frames.
7. Если skeletal flag: читать extension после единственного bind frame, проверять `SKL5+`, hierarchy/weight/pose data; создать runtime skeleton и skinning data.
8. Рассчитать model bounds из декодированных float positions/poses; настроить static/dynamic bounds для animated model.
9. На draw: выбрать logical frame/pose, интерполировать обычные vertex frames или вычислить bone matrices, skin vertex position/normal (и tangent если используется normal map), выбрать skin и отрисовать triangles.
10. Сохранить прежний draw path для обычных MDL и KMD без auxiliary maps/skeleton. Не применять новые флаги к `IDPO`.

### 8.1 Безопасность парсинга

Файл — недоверенный бинарный input. Перед чтением payload проверять `offset <= file_size` и `requested_bytes <= file_size-offset`; проверять overflow при `width*height*channels`, `numverts*13`, `pose_count*bone_count*64`, `numtris*16`. Проверять upper bounds для counts, parent references, triangle/UV vertex indices, skin channel count и aux flags. Отклонять NaN/Inf в геометрии/матрицах/weights/intervals. Не доверять bounds и scale без sanity checks. Любая неизвестная extension должна быть rejected safely либо пропущена только если её длина явно присутствует в протоколе; сейчас extension length не задана, поэтому неизвестный tag нельзя безопасно пропустить.

## 9. Рендеринг, материалы, transparency

- Base skin выбирается из загруженного skin frame; KMD textures не индексированные и не должны проходить через player-colormap translation.
- Alpha channel у RGBA skin применяется к holey/transparent model semantics согласно правилам самого движка. Kabluk включает MF_HOLEY flag из model `flags`; alpha test на alias path не выводится только из наличия RGBA.
- Chrome/reflection используют inline mask плюс environment map/lighting effect; маска не меняет базовый skin.
- Normal map участвует только когда `aux_flags & 4` и bump mapping включён. При выключенной функции результат должен совпадать с обычным KMD rendering.
- Normal transform для skeletal mesh должен быть правильным для non-uniform scale (inverse-transpose), tangent переортогонализуется; учитывать mirrored UV handedness и seam vertex splitting.
- VBO mesh builder должен создавать triangle-corner UVs, учитывать facesfront/onseam и преобразовывать UV orientation одинаково с upload base/normal maps.

## 10. Поддержка файлов разных поколений

Рекомендуемая матрица:

| Возможность | KMD v1 | KMD v2 | KMD v3 current |
|---|---|---|---|
| Float xyz per vertex | Да | Да | Да |
| RGB/RGBA skins с per-image channel count | базовые ветки могут отличаться | Да | Да |
| Per-skin aux flags | Нет | Да | Да |
| Chrome/reflection masks inline | Нет | Да | Да |
| Normal map bit 4 | Нет | Старые v2 файлы обычно не используют | Да, Kabluk extension |
| Skeletal SKL7 | Нет | Не обязательна | Да, если skeletal flag установлен |

Практическая совместимость: читать версии/функции раздельно. Наличие `KMD` и version 3 не означает, что файл обязательно skeletal или имеет карты. Если v3 skin flags равны нулю — это допустимый обычный KMD. Старый файл без maps не должен читать следующие ST-координаты как mask payload. Для KMD v1, если такой вариант требуется, layout должен устанавливаться отдельно из фактического historical writer; текущий Kabluk engine и Blender экспорт ориентированы на version 3.

## 11. Чек-лист реализации в другом движке

### Загрузка

- [ ] Распознать magic `KMD\0`, версию и точные field widths/endian.
- [ ] Не трактовать float vertex payload как MDL byte quantization.
- [ ] Поддержать skin `channels=3/4`, skin groups и intervals.
- [ ] Разобрать flags+RGBA payload per top-level skin в правильном порядке.
- [ ] Поддержать UV seam/facesfront semantics.
- [ ] Поддержать обычные frames/groups и frame interpolation.
- [ ] Для skeletal bit30 физически прочитать один bind frame, затем SKL7.
- [ ] Поддержать parent hierarchy, inverse-bind/rest, basis poses, weights и frame interval.
- [ ] Воспроизвести Kabluk top-4 weight truncation для совместимого результата или явно документировать другое.
- [ ] Отобразить inline normal map в tangent space и не ломать UV mirrored islands.
- [ ] Проверить старые KMD без flags/maps/SKL и обычный MDL separate code path.

### Валидация/тестовые assets

Подготовить fixtures как минимум: (a) одиночный RGB skin + vertex frames, (b) RGBA skin с alpha, (c) skin group, (d) chrome/reflection flags, (e) normal-only bit 4, (f) все 3 auxiliary maps сразу, (g) mirrored UV + seam, (h) 30/60 FPS SKL7 с parent/child, 1/4/>4 influences, (i) skeletal flag без extension (ожидается отказ), (j) усечённые и overflow-файлы, (k) KMD без карт и старый MDL контроль.

Сравнить frame names/ranges, positions, UV orientation, alpha, animation duration и 10/30/60 samples. Для нормалей использовать constant flat normal `(128,128,255)` как invariant test: результат освещения должен практически совпасть с геометрической нормалью. Проверить направленную normal pattern на разных UV islands и на деформируемом skeletal mesh.

## 12. Источники истины в репозитории

- `Tools/blender/kabluk_model_io/mdl.py` — binary reader/writer KMD, auxiliary masks/maps и SKL7 serialization.
- `Tools/blender/kabluk_model_io/export_mdl.py` — экспорт Blender skins, UV/triangles, vertex/skeletal samples, masks.
- `Tools/blender/kabluk_model_io/import_mdl.py` — импорт skins/masks и Blender material assignment.
- `Quake/gl_model.c` — runtime parsing KMD skins, frames, skeleton, validation.
- `Quake/gl_model.h` — alias texture slots, vertex/pose structs.
- `Quake/gl_mesh.c` — alias mesh/VBO preparation.
- `Quake/r_alias.c` — runtime alias shading, skeletal animation and model normal-map sampling.
- `Quake/r_world.c` — BSP bump mapping reference; это отдельный world-surface path, не KMD alias implementation.

### Важное ограничение текущей реализации

Этот документ специфицирует то, что записывает/читает текущий код, а не обещает полноценный перенос всех Maya/Blender rig semantics. В частности, SKL7 содержит редакторские inheritance flags, но Kabluk runtime в показанном loader их пропускает; runtime shader использует до четырёх influences; tangent data в KMD отсутствует. Для другого движка это места, где нужно осознанно выбрать: точная совместимость с Kabluk или более полная интерпретация метаданных.
