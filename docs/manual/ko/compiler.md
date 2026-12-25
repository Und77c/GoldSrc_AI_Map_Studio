# 컴파일 안내

F9로 빌드 창을 열고 시작하면 저장하지 않은 변경 사항도 포함됩니다. Shift+F9는 옵션만 저장합니다. 빌드 메뉴에서 컴파일러를 설정하고 실행 중인 작업을 취소하거나 메시지를 내보낼 수 있습니다.

| 단계 | 역할 | 선택 기준 |
| --- | --- | --- |
| CSG | 벽과 바닥 등의 브러시를 처리하고 중간 파일 생성 | 처음부터 빌드할 때 보통 |
| BSP | 공간을 분할하고 `level.bsp`에 형상 기록 | 첫 빌드에서 보통 |
| VIS | 각 지점에서 보일 수 있는 영역 계산 | 보통, 시험용은 빠르게, 정밀 계산은 전체 |
| LIGHT (RAD) | 표면의 조명 계산 | 보통 또는 추가 샘플링 |

## 작업별 빠른 안내

| 목적 | 방법 |
| --- | --- |
| 초안 빌드 | F9 전문가 모드에서 표준 빌드를 선택합니다. 보이는 개체만 빌드하는 옵션과 게임 실행 옵션을 끄고 시작합니다. Alt+F3로 진행 상황을 확인합니다. 결과물은 `level.bsp`입니다. |
| BSP 또는 VIS부터 이어서 빌드 | 같은 프로젝트에서 성공한 빌드의 `manifest.json`이 있는 폴더를 선택합니다. BSP에는 `level.p0` 등 CSG 중간 파일이 필요합니다. VIS에는 `level.bsp`와 `level.prt`가 필요합니다. |
| 품질 설정 재사용 | 빌드 기록에서 항목 하나를 선택하고 ‘F9 설정 재사용…’을 누릅니다. VIS와 LIGHT를 확인하고 저장합니다. |
| 명령 복원 | ‘완전한 빌드 설정 복원’으로 설정을 불러온 뒤 F9로 현재 초안을 빌드합니다. ‘기록된 상태로 재실행’은 보관된 입력으로 즉시 빌드합니다. |
| 옵션 검색 | 안내서에서 Ctrl+F를 누르세요. 마지막 표에서 SDHLT와 HLTools의 단계별 옵션을 확인할 수 있습니다. |

## 도구와 입력 선택

SDHLT 또는 HLTools를 설치하려면 도움말의 업데이트 확인에서 **설치 및 사용**을 누르세요. GAMS가 공식 Windows 패키지와 네 단계를 확인한 뒤 현재 설정을 전환합니다. 업데이트 창에서 자동 업데이트를 켜 두면 사용 중인 도구 모음의 새 버전도 자동으로 설치됩니다.

이미 압축을 푼 새 버전으로 바꾸려면 컴파일러 설정에서 **로컬 컴파일러 선택…**를 여세요. 도구 종류와 실행 파일이 있는 폴더를 선택한 뒤 **컴파일러 탐지**를 누르세요. 각 단계의 버전과 경로를 확인하고 **이 도구 모음 사용**을 누른 뒤 설정을 저장하세요. 개별 프로그램을 지정했던 단계까지 현재 게임 설정의 네 단계가 모두 바뀝니다.

맵에서 F2를 누르고 게임 설정의 컴파일러 항목을 열거나 F9에서 컴파일러 설정을 엽니다. 고급 설정에서 도구 모음과 실행 파일 폴더를 선택합니다. hlcsg, hlbsp, hlvis, hlrad는 설치된 버전에 따라 ZHLT 또는 VHLT입니다. VHLT는 `_x64` 이름도 인식합니다. sdhl로 시작하면 SDHLT, qcsg·qbsp2·vis·qrad는 Valve SDK, 단일 hltools는 HLTools, gams_mock 네 개는 테스트 컴파일러입니다.

CSG, BSP, VIS, RAD 각 단계에 별도 도구 모음을 지정할 수 있습니다. 단계별 실행 파일을 직접 지정하면 해당 경로를 우선합니다. 저장하기 전에 컴파일러 설정에서 경로, 버전, 지원 인수를 확인합니다.

보이는 오브젝트만 빌드하는 기능은 일부 구역을 확인할 때 사용합니다. 전체 맵을 빌드할 때는 끄세요. 빌드 기록 → 빌드 입력에서 디스크의 MAP, 현재 초안 또는 기록의 스냅샷을 입력으로 고릅니다. 검사·릴리스 유형, 스레드 수, 단계 제한 시간도 설정할 수 있습니다. 스레드 0은 컴파일러 기본값입니다.

## 전체 또는 일부만 빌드하기

처음 빌드할 때 CSG와 BSP를 보통으로 설정합니다. 구조만 확인할 때는 VIS와 LIGHT를 건너뜁니다. 빠른 검사는 빠른 VIS와 보통 LIGHT를, 표준 빌드는 두 단계 모두 보통을 사용합니다.

조명만 다시 계산하려면 F9에서 CSG, BSP, VIS를 건너뛰고 LIGHT를 켭니다. 빌드 기록 → 빌드 입력에서 RAD만 선택해도 됩니다. 같은 프로젝트에서 BSP를 만든 기록 중 `manifest.json`이 있는 폴더를 선택하세요. 이전 VIS 결과가 있으면 유지하고 새 폴더에 조명을 계산합니다. 벽을 옮기거나 WAD를 바꿨다면 CSG와 BSP부터 다시 빌드합니다.

점 엔티티 속성만 바꿨다면 CSG에서 엔티티만 갱신을 선택하고 BSP를 건너뛴 뒤 예전 BSP 빌드를 지정할 수 있습니다. 도구가 `-onlyents`를 지원해야 하고 월드 형상, 브러시 엔티티, WAD, RAD가 일치해야 합니다.

기록 한 건을 선택해 그대로 다시 실행하면 당시 설정과 MAP, WAD, 선택적 RAD 스냅샷을 사용합니다. 패키징에도 보관된 소리, 모델, 스프라이트, 모델 부속 파일을 사용합니다. 옛 설정을 현재 맵에 쓰려면 설정을 복원하고 F9로 빌드하세요.

## 전문가 모드

체크 상자로 단계를 켜고 위·아래 버튼으로 VIS와 LIGHT 순서를 변경합니다. 조명 전 BSP를 보관하려면 BSP를 두 단계보다 앞에 둡니다. 완료 후 확인할 파일로 `$file.bsp`를 선택합니다. `$file`은 작업 중인 이름 `level`입니다. 파일 존재 검사는 기존 파일도 허용하고 새로 생성 또는 갱신 검사는 생성되거나 내용이 바뀌어야 통과합니다.

BSP 파일 복사에서 `before-light.bsp`를 지정하면 확인을 통과한 뒤 내보내기 폴더의 BSP 하위 폴더에 저장됩니다. VIS에만 스레드 두 개를 쓰려면 추가 인수에 `-threads 2`를 입력합니다. 공백이 있는 값은 큰따옴표로 묶습니다. 현재 설정을 복제해 프로필 이름을 붙이거나 기존 사용자 프로필을 갱신하고 Shift+F9에서 저장하세요.

## 결과 읽기와 배포

Alt+F3은 메시지 표시, Break는 중단, Ctrl+Shift+P는 출력 내보내기입니다. 빌드마다 `build_qa` 또는 `build_release`에 별도 폴더가 생깁니다. `build.log`에는 출력, `manifest.json`에는 입력·명령·결과물, `qa.json`과 `qa.html`에는 검사 결과가 있습니다.

누락된 파일은 맵의 참조 이름과 리소스 경로를 확인합니다. `actorT.mdl` 같은 별도 텍스처는 주 모델 옆에 둡니다. 지원하지 않는 인수는 단계별 프로그램과 전문가 옵션을 확인합니다. 스냅샷을 재사용할 수 없으면 처음부터 빌드합니다. 예상 출력이 없으면 단계 로그를 여세요. CSG에서는 `$file.p0`를, BSP 생성 후에는 `$file.bsp`를 검사할 수 있습니다.

F9에서 텍스처 포함 및 리소스 패키징을 켭니다. BSP 빌드에 성공하면 빌드 폴더의 `package.zip`을 배포하세요. 압축을 풀 때 폴더 구조를 유지하면 지도는 `maps/level.bsp`에, 참조한 환경음은 `sound/ambience/fan.wav` 같은 게임 경로에 배치됩니다. 매니페스트의 `package_files`에서 파일 목록을 확인할 수 있습니다.

## 이어서 빌드할 단계와 F9 검사

VIS만 계산하려면 level.bsp와 level.prt가 필요하고 LIGHT만 계산하려면 level.bsp가 필요합니다. 텍스처 발광을 지정한 RAD 파일만 수정했다면 기존 VIS를 유지할 수 있습니다. 같은 프로젝트에서 manifest.json이 있는 이전 성공 빌드 폴더를 선택하세요. 벽이나 WAD, 앞 단계의 인수를 변경했다면 영향을 받는 단계부터 다시 빌드합니다.

모든 면이 ORIGIN인 브러시가 worldspawn에 속하면 F9 문제 목록에 엔티티, 브러시 번호, MAP 시작 줄이 표시됩니다. 회전문의 경첩이라면 문짝과 같은 func_door_rotating에 넣고 불필요한 표시는 삭제하세요.

## 모델 출력과 BSP 비교

WAD를 불러오고 브러시를 선택한 뒤 마우스 오른쪽 메뉴에서 MDL 변환을 선택합니다. 즉시 변환하면 프로젝트의 models/gams/에 저장됩니다. Ctrl+Z로 브러시를 복원해도 파일은 남습니다. 나중에 변환한다면 표시를 MAP에 저장하고 GAMS에서 F9로 빌드용 복사본을 변환합니다. 성공하면 package/maps/와 package/models/gams/를 확인하세요.

빌드 기록에서 Ctrl을 누른 채 두 항목을 선택하고 같은 관찰 지점과 목표 지점의 좌표를 X Y Z 순서로 공백을 두고 입력합니다. 차이는 B − A입니다. 좌표가 같아도 리프 번호는 달라질 수 있습니다. PVS는 보일 가능성이 있는 리프의 집합입니다. 여러 리프가 참조하는 월드 면은 한 번만 세고 문 같은 하위 모델은 제외합니다. 시선 방향은 반영하지 않으므로 실제 FPS는 별도로 측정하세요.

## 컴파일러 매개변수 찾기

Ctrl+F로 검색하세요. 각 열에는 F9 목록에 해당 옵션이 표시되는 단계가 나옵니다. ALL은 네 단계 모두를 뜻하며, 대시는 해당 항목이 없음을 뜻합니다. `-scale`은 CSG에서 지형의 크기를, RAD에서 밝기를 조절합니다.

두 항목은 설명만 제공합니다. `-lights`는 프로젝트의 RAD 파일을 사용합니다. HLTools 1.27.0에서는 `-maxdistance` 거리 제한이 아직 구현되지 않았습니다. 실제 지원 여부는 컴파일러 검색 결과와 빌드 로그에서 확인하세요.

### 공통 설정

| 매개변수 | SDHLT | HLTools | 용도 |
| --- | --- | --- | --- |
| `-chart` | ALL | — | BSP 통계표를 출력합니다. |
| `-console` | ALL | — | 0이면 컴파일러 콘솔 창을 숨깁니다. |
| `-dev` | ALL | — | 디버그 메시지 수준을 설정합니다. |
| `-estimate` | ALL | — | 진행 상황에 예상 빌드 시간을 표시합니다. |
| `-high` | ALL | — | 높은 우선순위로 컴파일합니다. |
| `-lang` | ALL | — | 컴파일러 언어 파일을 지정합니다. |
| `-lightdata` | ALL | RAD | 조명 데이터 한도(KB)를 설정합니다. |
| `-low` | ALL | — | 낮은 우선순위로 컴파일합니다. |
| `-noestimate` | ALL | — | 진행 상황에서 예상 시간을 숨깁니다. |
| `-noinfo` | ALL | — | 도구 설정 요약을 숨깁니다. |
| `-nolog` | ALL | — | 컴파일러 자체 로그 파일을 끕니다. |
| `-texdata` | ALL | RAD | 텍스처 데이터 한도(KB)를 설정합니다. |
| `-threads` | ALL | ALL | 이 단계의 작업 스레드 수를 1~256으로 설정합니다. |
| `-verbose` | ALL | — | 자세한 컴파일 메시지를 표시합니다. |

### CSG

| 매개변수 | SDHLT | HLTools | 용도 |
| --- | --- | --- | --- |
| `-brushunion` | CSG | CSG | 브러시 겹침 경고가 발생하는 비율을 설정합니다. |
| `-clipeconomy` | CSG | — | 충돌 노드를 최적화합니다. |
| `-cliptype` | CSG | CSG | 충돌 헐 생성 알고리즘을 선택합니다. |
| `-hullfile` | CSG | CSG | 사용자 지정 헐 크기를 사용합니다. 상대 경로는 MAP 파일 폴더 기준입니다. |
| `-noclip` | CSG | CSG | 충돌 헐 생성을 건너뜁니다. |
| `-nolightopt` | CSG | CSG | 이름이 있는 조명의 targetname을 유지합니다. |
| `-nonullifytrigger` | CSG | — | 트리거의 AAATRIGGER 면을 유지합니다. |
| `-nonulltex` | CSG | — | NULL 텍스처가 있는 면을 유지합니다. |
| `-noresetlog` | CSG | — | 기존 로그 파일에 이어 씁니다. |
| `-noskyclip` | CSG | CSG | 하늘 브러시의 추가 충돌 지오메트리를 생성하지 않습니다. |
| `-notextconvert` | CSG | — | game_text의 원래 문자 인코딩을 유지합니다. |
| `-nowadautodetect` | CSG | CSG | 사용하지 않는 WAD 항목을 유지합니다. 동작은 도구와 텍스처 모드에 따라 달라집니다. |
| `-nowadtextures` | CSG | — | 사용한 텍스처를 BSP에 포함합니다. |
| `-nullfile` | CSG | CSG | NULL로 변환할 항목 목록을 읽습니다. |
| `-nullifytrigger` | — | CSG | GAMS가 기본적으로 이 옵션을 한 번 추가하여 AAATRIGGER 면을 NULL로 바꿉니다. |
| `-onlyents` | CSG | CSG | CSG를 엔티티만 업데이트하도록 설정합니다. |
| `-scale` | CSG | CSG | 맵 지오메트리의 크기를 균일하게 조절합니다. |
| `-skyclip` | CSG | — | 하늘 브러시에 추가 충돌 지오메트리를 생성합니다. |
| `-tiny` | CSG | — | 면적이 이 값보다 작은 브러시 면을 버립니다. |
| `-viewsurface` | CSG | — | 브러시 면 확인용 디버그 데이터를 기록합니다. |
| `-wadautodetect` | CSG | — | WAD 자동 감지를 켭니다. |
| `-wadcfgfile` | CSG | CSG | 지정한 WAD 설정 파일을 사용합니다. |
| `-wadconfig` | CSG | CSG | WAD 설정 파일에서 그룹을 선택합니다. |
| `-wadinclude` | CSG | CSG | 지정한 이름과 일치하는 WAD의 텍스처를 BSP에 포함합니다. |
| `-wadtextures` | — | CSG | 외부 WAD 참조를 유지합니다. |
| `-worldextent` | — | CSG | 월드 지오메트리 범위를 설정합니다. |
| `-worldextent` | CSG | — | 월드 전체 너비를 설정합니다. 기본값은 65536으로 원점 양쪽으로 각각 32768유닛입니다. |

### BSP

| 매개변수 | SDHLT | HLTools | 용도 |
| --- | --- | --- | --- |
| `-allleaks` | — | BSP | 발견한 모든 누수를 보고합니다. |
| `-client` | BSP RAD | — | NetVIS 지원 버전의 작업 클라이언트 번호를 지정합니다. |
| `-leakonly` | BSP | BSP | 누수 검사 후 중지합니다. |
| `-maxnodesize` | BSP | BSP | 분할 전 포털 노드의 최대 크기입니다. |
| `-nobrink` | BSP | BSP | 충돌 모서리 보정을 끕니다. |
| `-noclip` | BSP | BSP | 충돌 헐 처리를 건너뜁니다. |
| `-noclipnodemerge` | BSP | BSP | 중복 충돌 노드 병합을 끕니다. |
| `-nofill` | BSP | BSP | 맵 외부 공간을 채우지 않습니다. |
| `-nohull2` | BSP | BSP | 대형 몬스터 등이 사용하는 헐 2를 건너뜁니다. |
| `-nohull3` | BSP | — | 충돌 헐 3을 건너뜁니다. 앉은 플레이어와 밀 수 있는 작은 물체의 충돌에 영향을 줍니다. |
| `-noinsidefill` | BSP | BSP | 비어 있는 밀폐 공간을 채우지 않습니다. |
| `-nonulltex` | BSP | BSP | NULL 면을 유지합니다. |
| `-noopt` | BSP | BSP | 사용하지 않는 평면과 텍스처 매핑 정보를 BSP에 유지합니다. |
| `-notjunc` | BSP | BSP | T자 접합부 처리를 끕니다. |
| `-subdivide` | BSP | BSP | 표면 세분화 크기입니다. |
| `-viewportal` | BSP | — | 포털 경계를 디버그 포인트 파일에 기록합니다. |

### VIS

| 매개변수 | SDHLT | HLTools | 용도 |
| --- | --- | --- | --- |
| `-connect` | VIS | — | NetVIS 호스트에 연결합니다. 지원 버전에서만 사용하세요. |
| `-fast` | VIS | VIS | VIS를 빠른 모드로 설정합니다. |
| `-full` | VIS | — | VIS를 전체 모드로 설정합니다. |
| `-maxdistance` | — | VIS | HLTools 1.27.0은 이 옵션을 인식하지만 거리 제한은 아직 구현되지 않았습니다. |
| `-maxdistance` | VIS | — | 가시성 계산 거리를 제한합니다. |
| `-nofixprt` | VIS | VIS | J.A.C.K.용 포털 파일 재작성을 건너뜁니다. |
| `-nofull` | — | VIS | 일반 가시성 계산을 사용합니다. VIS도 일반으로 설정하세요. |
| `-port` | VIS | — | NetVIS 포트를 지정합니다. |
| `-rate` | VIS | — | NetVIS 상태 갱신 빈도입니다. |
| `-server` | VIS | — | NetVIS 호스트로 실행합니다. 지원 버전에서만 사용하세요. |

### RAD

| 매개변수 | SDHLT | HLTools | 용도 |
| --- | --- | --- | --- |
| `-ambient` | RAD | RAD | 전역 주변광을 설정합니다. 각 성분은 보통 0~1입니다. |
| `-ao` | RAD | RAD | 주변광 차폐를 구워 모서리와 움푹한 부분을 어둡게 합니다. |
| `-aoambient` | — | RAD | 차폐가 주변광에 미치는 비율입니다. |
| `-aobias` | — | RAD | 광선 시작점을 표면 법선 방향으로 옮겨 이음새의 왜곡을 줄입니다. |
| `-aobounce` | — | RAD | 차폐가 반사광에 미치는 비율입니다. |
| `-aocolor` | RAD | — | 차폐 색을 빨강, 초록, 파랑 순으로 지정합니다. 기본값은 0 0 0입니다. |
| `-aodebug` | — | RAD | 검사용 차폐 값을 라이트맵에 기록합니다. |
| `-aodirect` | — | RAD | 차폐가 직접광에 미치는 비율입니다. |
| `-aodist` | — | RAD | 주변광 차폐 적용 거리입니다. |
| `-aofalloff` | — | RAD | 거리에 따른 주변광 차폐 감쇠 방식을 선택합니다. |
| `-aoflat` | — | RAD | 반사율에 따른 차폐 다중 반사를 끕니다. |
| `-aogain` | RAD | — | 주변광 차폐 감쇠를 설정합니다. 1보다 작으면 퍼지고 1보다 크면 모서리에 집중됩니다. |
| `-aolevel` | RAD | — | 주변광 차폐 샘플링 수준입니다. 기본값은 3이며 높을수록 컴파일이 느려집니다. |
| `-aominweight` | RAD | — | 가중치가 이 값보다 낮은 차폐 광선을 건너뜁니다. 0이면 모두 유지합니다. |
| `-aomode` | RAD | — | 차폐 색 혼합 방식입니다. 0은 일반, 1은 더하기입니다. |
| `-aoopacity` | RAD | — | 차폐 강도입니다. 기본값은 1이며 0이면 효과를 숨깁니다. |
| `-aorays` | — | RAD | 주변광 차폐 샘플당 광선 수입니다. |
| `-aoscale` | RAD | — | 주변광 차폐 거리를 설정합니다. 값이 클수록 그림자가 멀리 뻗습니다. |
| `-aostats` | RAD | — | 빌드 로그에 주변광 차폐 통계를 기록합니다. |
| `-aostrength` | — | RAD | 전체 주변광 차폐 강도입니다. |
| `-aostudio` | RAD | — | 모델 차폐 추적 방식입니다. 0은 엔티티 설정, 1은 빠르게, 2는 보통, 3은 정밀입니다. |
| `-blockopaque` | RAD | RAD | 불투명 엔티티의 빛 차단 여부입니다. 0은 끄기, 1은 켜기입니다. |
| `-blur` | RAD | RAD | 라이트맵 흐림 정도입니다. |
| `-blurclamp` | RAD | — | 흐림 처리 시 그림자 경계의 빛 번짐을 줄입니다. 0이면 기존 필터를 사용합니다. |
| `-bounce` | RAD | RAD | 빛 반사 횟수를 설정합니다. 0이면 직접광만 사용합니다. |
| `-chop` | RAD | RAD | 일반 텍스처의 조명 패치 크기입니다. |
| `-circus` | RAD | RAD | 조명이 없는 영역을 디버그 색으로 표시합니다. |
| `-colourgamma` | RAD | RAD | RGB 채널별 감마를 설정합니다. |
| `-colourjitter` | RAD | RAD | RGB 채널마다 독립적인 노이즈를 추가합니다. |
| `-colourscale` | RAD | RAD | RGB 채널별 밝기 배율입니다. |
| `-compress` | RAD | RAD | 단일 채널 빛 전달 데이터의 압축 형식입니다. |
| `-coring` | RAD | RAD | 임계값보다 약한 빛을 버립니다. |
| `-customshadowwithbounce` | RAD | RAD | 반사광 계산에 사용자 지정 그림자를 포함합니다. |
| `-depth` | RAD | RAD | 반투명 재질에 빛이 침투하는 깊이입니다. |
| `-dlight` | RAD | RAD | 직접광 임계값입니다. |
| `-drawedge` | RAD | RAD | 평활화한 모서리 위치를 내보냅니다. |
| `-drawlerp` | RAD | RAD | 반사광 보간 디버그 정보를 표시합니다. |
| `-drawnudge` | RAD | RAD | 장애물을 피하기 위해 이동한 샘플을 표시합니다. |
| `-drawoverload` | RAD | RAD | 완전히 밝은 영역을 표시합니다. |
| `-drawpatch` | RAD | RAD | 조명 패치 위치를 내보냅니다. |
| `-drawsample` | RAD | RAD | 지정한 구 안의 조명 샘플을 내보냅니다. |
| `-dscale` | RAD | RAD | 직접광 강도 배율입니다. |
| `-dump` | RAD | RAD | 조명 패치 디버그 데이터를 내보냅니다. |
| `-dumpgather` | — | RAD | 각 면의 조명 샘플을 내보냅니다. |
| `-extra` | RAD | RAD | RAD 추가 샘플링을 켭니다. |
| `-fade` | RAD | RAD | 전체 빛 감쇠를 설정합니다. 클수록 도달 거리가 짧아집니다. |
| `-fast` | RAD | RAD | 조명을 빠르게 계산합니다. |
| `-gamma` | RAD | RAD | 라이트맵 감마입니다. |
| `-gpu` | — | RAD | Vulkan 지원 GPU로 조명 일부를 계산합니다. 지원되지 않는 작업은 CPU가 처리합니다. |
| `-incremental` | RAD | RAD | 반사광 전달 캐시를 재사용하거나 보존합니다. |
| `-jitter` | RAD | RAD | 조명 지터 성분을 설정합니다. |
| `-lightradius` | — | RAD | 반경이 지정되지 않은 조명의 기본 반경입니다. |
| `-lights` | RAD | RAD | 프로젝트에 지정한 RAD 조명 파일을 사용합니다. GAMS가 빌드 스냅샷에 포함합니다. |
| `-limiter` | RAD | RAD | 밝기 제한 임계값입니다. |
| `-minlight` | RAD | RAD | 표면의 최소 밝기입니다. |
| `-nobleedfix` | RAD | RAD | 빛샘 감소 보정을 끕니다. |
| `-nochart` | — | RAD | BSP 통계표를 숨깁니다. |
| `-noemitterrange` | RAD | RAD | 발광 텍스처의 방출 범위 보정을 끕니다. |
| `-nolerp` | RAD | RAD | 반사광 샘플 보간을 끕니다. |
| `-noopaque` | — | RAD | 불투명 엔티티가 드리우는 그림자를 끕니다. |
| `-nopaque` | RAD | — | 불투명 엔티티가 드리우는 그림자를 끕니다. |
| `-noskyfix` | RAD | RAD | 하늘광 보정을 끕니다. |
| `-nospread` | RAD | RAD | 햇빛의 각도 확산을 끕니다. |
| `-nostudioshadow` | RAD | RAD | 모델 그림자 추적을 끕니다. 일부 HLTools 버전에서는 모델 그림자를 무시하려면 이 옵션이 필요합니다. |
| `-nosubdivide` | RAD | RAD | 조명 패치 세분화를 끕니다. |
| `-notexscale` | RAD | RAD | 텍스처 배율과 무관하게 조명 패치 크기를 유지합니다. |
| `-notextures` | RAD | RAD | 반사광 계산에서 텍스처 색을 무시합니다. |
| `-pcf` | RAD | — | 그림자 경계를 부드럽게 합니다. 1이면 추가 샘플링을 끕니다. 값이 클수록 빌드가 느려집니다. |
| `-pre25` | RAD | RAD | Half-Life 25주년 업데이트 이전의 조명 제한값을 사용합니다. |
| `-rgbcompress` | RAD | RAD | RGB 빛 전달 데이터의 압축 형식입니다. |
| `-rgbtransfers` | RAD | RAD | 색상 채널별로 빛 전달을 계산합니다. |
| `-scale` | RAD | RAD | 전체 조명 강도 배율입니다. |
| `-sky` | RAD | RAD | 하늘 확산광 배율입니다. |
| `-smooth` | RAD | RAD | 면 사이의 조명 평활화 각도입니다. |
| `-smooth2` | RAD | RAD | 다른 텍스처 사이의 조명 평활화 각도입니다. |
| `-softsamples` | — | RAD | 부드러운 그림자 샘플당 광선 수입니다. |
| `-softsky` | RAD | RAD | 부드러운 하늘광입니다. 0은 끄기, 1은 켜기입니다. |
| `-texchop` | RAD | RAD | 발광 텍스처의 조명 패치 크기입니다. |
| `-texlightgap` | RAD | RAD | 발광 텍스처와 빛을 받는 면 사이의 거리 임계값입니다. |
| `-texreflectgamma` | RAD | RAD | 텍스처 반사율 감마입니다. |
| `-texreflectscale` | RAD | RAD | 흰색 텍스처의 반사율입니다. |
| `-vismatrix` | RAD | RAD | 조명 가시성 행렬 저장 방식을 선택합니다. |
| `-waddir` | RAD | RAD | WAD 검색 폴더를 추가합니다. |

F9 매개변수 표 참고 자료 · [SDHLT](https://github.com/seedee/SDHLT/blob/v1.3.1/README.md#compile-parameters) · [HLTools](https://github.com/speedrun-16/hltools#csg)
