# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright 2026 ra2-decomp contributors

"""Explanations and Chinese translations of the game's property (field) names.

CURATED holds hand-written entries for the fields of the main object, type and house classes.
Every other name is split into its words and translated through GLOSSARY, so each property gets
at least a literal reading.
"""

import re

# Name | English explanation | Chinese name | Chinese explanation (optional)
CURATED_TEXT = r"""
ID | Unique number of this object in the game's object tracking | 编号 | 游戏对象跟踪中的唯一编号
AbstractFlags | Flags marking which kind of object this is | 抽象标志 | 标记对象种类的标志位
RefCount | COM reference count | 引用计数 | COM 引用计数
Dirty | Changed since the last save | 已修改 | 自上次保存后已改变
IniName | Section name in rulesmd.ini that defines this type | INI 名称 | 在 rulesmd.ini 中定义此类型的节名
UINameLabel | String-table label of the displayed name | 界面名称标签 | 显示名称在字符串表中的标签
UIName | Name shown to the player, from the string table | 界面名称 | 显示给玩家的名称，来自字符串表
GivenName | Name given to this instance by a map or script | 指定名称 | 地图或脚本给此实例起的名字
Riser | Offset used while the object rises out of the ground | 升起偏移 | 物体从地下升起时的偏移
Next | Next object in the same map cell | 下一个 | 同一格子中的下一个物体
Tag | Trigger tag attached to this object | 触发标签 | 附加在此物体上的触发标签
AttachedBomb | Ivan bomb stuck to this object | 附着炸弹 | 粘在此物体上的伊文炸弹
Strength | Current hit points | 生命值 | 当前生命值
EstimatedHealth | Health as the AI expects it after pending damage | 估计生命值 | AI 估计的受到待处理伤害后的生命值
IsDown | Placed on the map | 已放置 | 已放置在地图上
IsInLimbo | Removed from the map, e.g. inside a transport or factory | 不在地图上 | 已从地图移除，例如在运输工具或工厂里
IsSelected | Selected by the player | 已选中 | 被玩家选中
IsOnBridge | Standing on a bridge | 在桥上 | 位于桥上
IsFalling | Falling, e.g. from a parachute drop | 正在下落 | 正在下落，例如伞降
IsActive | Alive and taking part in the game | 活动 | 存活并参与游戏
Layer | Draw layer: underground, surface, ground, air or top | 图层 | 绘制图层：地下、地表、地面、空中或顶层
IsVisible | Visible to the player | 可见 | 对玩家可见
Position | World coordinate in leptons; 256 leptons are one cell | 位置 | 以细格为单位的世界坐标；256 细格为一格
LineTrailer | Line trail drawn behind the object | 尾迹 | 物体后方绘制的线状尾迹
Parachute | Parachute animation while dropping | 降落伞 | 下落时的降落伞动画
CurrentMission | What the object is doing now: guard, move, attack... | 当前任务 | 物体当前在做什么：警戒、移动、攻击……
SuspendedMission | Mission to return to after the current one | 挂起任务 | 当前任务完成后要恢复的任务
MissionQueue | Mission waiting to start next | 排队任务 | 等待下一个开始的任务
Status | Step within the current mission | 任务阶段 | 当前任务中的步骤
Timer | Countdown to the next mission step | 计时器 | 到下一任务步骤的倒计时
RadioLinks | Objects this one is in radio contact with, e.g. a refinery and its miner | 无线电联系 | 与此物体保持联系的物体，例如精炼厂和它的矿车
Cargo | Passengers carried | 乘员 | 运载的乘客
Transporter | Transport this object is riding in | 运输工具 | 此物体所乘的运输工具
CurrentTurretNumber | Turret in use, for units with several | 当前炮塔 | 使用中的炮塔（多炮塔单位）
CurrentWeaponNumber | Weapon slot in use | 当前武器 | 使用中的武器槽
CurrentRanking | Veterancy rank: rookie, veteran or elite | 当前等级 | 经验等级：新兵、老兵或精英
CurrentGattlingStage | Spin-up stage of a gattling weapon | 加特林阶段 | 加特林武器的转速阶段
GattlingValue | Gattling spin-up counter | 加特林值 | 加特林转速计数
InitialOwner | House that first owned the object | 初始所属 | 最初拥有此物体的一方
Veterancy | Experience; 1.0 is veteran, 2.0 is elite | 经验 | 经验值；1.0 为老兵，2.0 为精英
ArmorBias | Multiplier on armour | 装甲加成 | 装甲倍率
FirepowerBias | Multiplier on weapon damage | 火力加成 | 武器伤害倍率
IronCurtainTimer | Time left under the Iron Curtain | 铁幕计时 | 铁幕剩余时间
ForceShielded | Protected by the Force Shield | 力场护盾 | 受力场护盾保护
Deactivated | Shut down, e.g. a robot tank without power | 已停用 | 已停止运作，例如无电的机器人坦克
DrainTarget | Building this Floating Disc is draining | 吸取目标 | 镭射幽浮正在吸取的建筑
DrainingMe | Floating Disc draining this building | 吸取者 | 正在吸取此建筑的镭射幽浮
Disguised | Wearing a disguise | 已伪装 | 正在伪装
ReloadTimer | Countdown to the next ammo reload | 装填计时 | 到下次装填弹药的倒计时
RadarPos | Position on the radar map | 雷达位置 | 在雷达小地图上的位置
SpiedBy | Houses whose spies have entered this building, as bits | 被侦察 | 已派间谍进入此建筑的各方（位标志）
Group | Team number set with Ctrl+digit, or -1 | 编队 | 用 Ctrl+数字 设置的编队号，-1 为无
House | Owner | 所属 | 拥有者
Cloak | Cloak state: uncloaked, cloaking, cloaked or uncloaking | 隐形状态 | 隐形状态：未隐形、隐形中、已隐形、显形中
WarpFactor | Fade amount while cloaking or chrono-warping | 扭曲系数 | 隐形或超时空传送时的淡化程度
GeneratingGap | Creating shroud as a Gap Generator | 产生黑幕 | 作为裂缝产生器正在产生黑幕
GapRadius | Radius of the gap shroud | 黑幕半径 | 裂缝黑幕的半径
TemporalImUsing | Chrono beam this object fires | 使用的时空武器 | 此物体发射的超时空光束
TemporalTargetingMe | Chrono beam erasing this object | 针对我的时空武器 | 正在抹除此物体的超时空光束
IsImmobilized | Cannot move | 无法移动 | 无法移动
ChronoLockRemaining | Frames left frozen after a chrono jump | 超时空锁定剩余 | 超时空传送后剩余的冻结帧数
Berzerk | Attacking everything, from a Chaos Drone | 狂暴 | 受神经突击车影响而攻击一切
BerzerkDurationLeft | Frames of berserk left | 狂暴剩余时间 | 剩余狂暴帧数
TarCom | Current attack target (target computer) | 攻击目标 | 当前攻击目标（target computer）
SuspendedTarCom | Attack target to return to | 挂起的攻击目标 | 之后要恢复的攻击目标
CaptureManager | Mind-control manager of a Yuri unit | 控制管理器 | 尤里单位的心灵控制管理器
MindControlledBy | Unit that mind-controls this one | 被谁控制 | 心灵控制此单位的单位
MindControlledByHouse | Owner before mind control | 被控制前所属 | 被心灵控制前的所属方
SpawnManager | Manager of spawned aircraft, e.g. a carrier's hornets | 子机管理器 | 子机管理器，例如航母的舰载机
SpawnOwner | Carrier or launcher that spawned this | 母体 | 发射此单位的母舰或发射器
SlaveManager | Manager of a slave miner's slaves | 奴隶管理器 | 奴隶矿场的奴隶管理器
SlaveOwner | Slave miner this slave works for | 奴隶主 | 此奴隶所属的奴隶矿场
OriginallyOwnedByHouse | Owner before capture | 原所属 | 被占领前的所属方
Ammo | Ammunition left; -1 means unlimited | 弹药 | 剩余弹药；-1 表示无限
PurchasePrice | Credits paid to build it | 购买价格 | 建造时支付的资金
PrimaryFacing | Body facing | 车身朝向 | 车身朝向
SecondaryFacing | Turret facing | 炮塔朝向 | 炮塔朝向
BarrelPitch | Barrel elevation | 炮管俯仰 | 炮管俯仰角
IsSinking | Sinking after destruction | 正在沉没 | 被摧毁后正在沉没
IsOwnedByPlayer | Belongs to the local player | 属于玩家 | 属于本地玩家
IsDiscoveredByPlayer | Seen by the player | 被玩家发现 | 已被玩家看到
IsCloakable | Can cloak | 可隐形 | 可以隐形
IsInTransport | Riding in a transport | 在运输工具中 | 正乘坐运输工具
IsCrashing | Crashing aircraft | 正在坠毁 | 正在坠毁的飞机
EMPLockRemaining | Frames left disabled by an EMP | 电磁脉冲剩余 | 被电磁脉冲瘫痪的剩余帧数
Disguise | Object this spy or mirage tank looks like | 伪装外形 | 间谍或幻影坦克伪装成的物体
DisguisedAsHouse | House this disguise appears to belong to | 伪装所属 | 伪装后看起来所属的一方
Speed | Current speed fraction | 速度 | 当前速度比例
SpeedBias | Multiplier on speed | 速度加成 | 速度倍率
NavCom | Current movement destination (navigation computer) | 移动目标 | 当前移动目的地（navigation computer）
SuspendedNavCom | Movement destination to return to | 挂起的移动目标 | 之后要恢复的移动目的地
NavQueue | Queued waypoints | 路径点队列 | 排队的路径点
MegaMission | Mission given by the player's order | 玩家命令任务 | 玩家命令给出的任务
MegaDestination | Destination of the player's order | 玩家命令目的地 | 玩家命令的目的地
MegaTarget | Target of the player's order | 玩家命令目标 | 玩家命令的目标
Team | AI team this unit belongs to | 小队 | 此单位所属的 AI 小队
Path | Planned facings, one per step | 路径 | 规划的每一步朝向
Locomotion | Locomotor: drive, walk, fly, hover, jumpjet... | 运动方式 | 运动器：驱动、步行、飞行、悬浮、喷射……
IsDeploying | Deploying now | 正在部署 | 正在部署
IsFiring | Firing now | 正在开火 | 正在开火
IsUnloading | Unloading passengers | 正在卸载 | 正在卸下乘员
IsIdle | Has nothing to do | 空闲 | 没有任务
ParalysisTimer | Time left paralysed | 瘫痪计时 | 剩余瘫痪时间
Class | This object's type: its rulesmd.ini entry | 类型 | 此物体的类型：其 rulesmd.ini 条目
FollowingMe | Unit following this one | 跟随者 | 跟随此单位的单位
IsHarvesting | Collecting ore | 正在采矿 | 正在采集矿石
IsDumping | Unloading ore at a refinery | 正在卸矿 | 正在精炼厂卸下矿石
Deployed | Deployed, e.g. a Siege Chopper on the ground | 已部署 | 已部署，例如落地的武装直升机
ToolTipText | Text shown when the pointer hovers | 提示文本 | 指针悬停时显示的文字
Doing | Current infantry animation sequence | 动作 | 当前步兵动画序列
Fear | How scared the infantry is; high values make it run | 恐惧 | 步兵的恐惧程度，过高会逃跑
IsProne | Lying down | 卧倒 | 卧倒
IsTechnician | Civilian technician | 是技师 | 平民技师
Factory | Production this building is running | 工厂 | 此建筑正在进行的生产
BState | Building animation state: idle, active, damaged... | 建筑状态 | 建筑动画状态：空闲、工作、受损……
Anims | Animations attached to the building | 动画 | 附加在建筑上的动画
Upgrades | Upgrades installed, e.g. on a power plant | 升级 | 已安装的升级，例如发电厂升级
IsPoweredOn | Has enough power to work | 已通电 | 电力足够，可以运作
IsCaptured | Captured by an engineer | 被占领 | 被工程师占领
Occupants | Infantry garrisoned inside | 进驻者 | 进驻其中的步兵
IsRepairing | Being repaired with the wrench | 正在维修 | 正在用扳手维修
PrismStage | Prism tower charging stage | 光棱阶段 | 光棱塔充能阶段
IsKamikaze | Flies into its target | 自杀式 | 撞向目标
NumParadropsLeft | Paradrop batches still to drop | 剩余伞降 | 还要投放的伞降批次
Armor | Armour type that warheads are weighed against | 装甲类型 | 弹头伤害按此装甲类型计算
MaxStrength | Full hit points | 最大生命值 | 满生命值
ImageData | Loaded SHP art | 图像数据 | 已加载的 SHP 图像
Voxel | Loaded voxel model | 体素 | 已加载的体素模型
GraphicName | Art file name, from artmd.ini | 图像名称 | 图像文件名，来自 artmd.ini
IsCrushable | Can be run over by tanks | 可被碾压 | 可以被坦克碾压
IsSelectable | Player can select it | 可选中 | 玩家可以选中
IsLegalTarget | Can be targeted | 可作为目标 | 可以被攻击
IsImmune | Takes no damage | 免疫伤害 | 不受伤害
IsVoxel | Drawn as a 3D voxel model | 体素模型 | 以三维体素模型绘制
Cost | Price in credits | 造价 | 价格（资金）
Soylent | Credits refunded when sold or recycled | 回收价值 | 出售或回收时返还的资金
TechLevel | Tech level needed to build it; -1 is never | 科技等级 | 建造所需科技等级；-1 为不可建造
Owner | Countries allowed to build it, as bits | 可建造国家 | 可建造此类型的国家（位标志）
Prerequisite | Buildings required before it can be built | 前提条件 | 建造之前需要的建筑
SightRange | Vision radius in cells | 视野 | 视野半径（格）
MaxPassengers | Passenger slots | 最大载员 | 乘员位数量
Weapons | Weapon slots, with firing offsets | 武器 | 武器槽及其开火偏移
EliteWeapons | Weapons used at elite rank | 精英武器 | 精英等级时使用的武器
WeaponCount | Number of weapon slots in use | 武器数量 | 使用中的武器槽数
DeathWeapon | Weapon fired when it dies | 死亡武器 | 死亡时发射的武器
Speed | Movement speed | 速度 | 移动速度
MaxSpeed | Top speed | 最大速度 | 最高速度
CameoData | Sidebar icon art | 图标数据 | 侧栏图标图像
CameoFilename | Sidebar icon file | 图标文件 | 侧栏图标文件
DeploysInto | Building it deploys into, e.g. an MCV into a construction yard | 部署为 | 部署后变成的建筑，例如基地车变成建造厂
UndeploysInto | Unit it packs up into | 收起为 | 收起后变成的单位
BuildLimit | Most of these a player may own | 建造上限 | 玩家最多可拥有的数量
Category | AI category: soldier, AFV, transport... | 类别 | AI 分类：士兵、装甲车、运输……
ParentCountry | Country this one is based on | 母国 | 此国家所基于的国家
Side | Side: Allied, Soviet or Yuri | 阵营 | 阵营：盟军、苏军或尤里
Scheme | Colour scheme | 配色 | 配色方案
GroundspeedBias | Multiplier on ground unit speed | 地面速度加成 | 地面单位速度倍率
AirspeedBias | Multiplier on aircraft speed | 空速加成 | 飞行器速度倍率
ROFBias | Multiplier on reload time (rate of fire) | 射速加成 | 装填时间（射速）倍率
CostBias | Multiplier on build cost | 造价加成 | 建造价格倍率
BuildSpeedBias | Multiplier on build time | 建造速度加成 | 建造时间倍率
ArmorInfantryMult | Country bonus: armour multiplier for infantry | 步兵装甲倍率 | 国家加成：步兵装甲倍率
ArmorUnitsMult | Country bonus: armour multiplier for vehicles | 车辆装甲倍率 | 国家加成：车辆装甲倍率
ArmorAircraftMult | Country bonus: armour multiplier for aircraft | 飞机装甲倍率 | 国家加成：飞机装甲倍率
ArmorBuildingsMult | Country bonus: armour multiplier for buildings | 建筑装甲倍率 | 国家加成：建筑装甲倍率
ArmorDefensesMult | Country bonus: armour multiplier for defences | 防御装甲倍率 | 国家加成：防御建筑装甲倍率
CostInfantryMult | Country bonus: cost multiplier for infantry | 步兵造价倍率 | 国家加成：步兵造价倍率
CostUnitsMult | Country bonus: cost multiplier for vehicles | 车辆造价倍率 | 国家加成：车辆造价倍率
CostAircraftMult | Country bonus: cost multiplier for aircraft | 飞机造价倍率 | 国家加成：飞机造价倍率
CostBuildingsMult | Country bonus: cost multiplier for buildings | 建筑造价倍率 | 国家加成：建筑造价倍率
CostDefensesMult | Country bonus: cost multiplier for defences | 防御造价倍率 | 国家加成：防御建筑造价倍率
SpeedInfantryMult | Country bonus: speed multiplier for infantry | 步兵速度倍率 | 国家加成：步兵速度倍率
SpeedUnitsMult | Country bonus: speed multiplier for vehicles | 车辆速度倍率 | 国家加成：车辆速度倍率
SpeedAircraftMult | Country bonus: speed multiplier for aircraft | 飞机速度倍率 | 国家加成：飞机速度倍率
BuildtimeInfantryMult | Country bonus: build-time multiplier for infantry | 步兵建造时间倍率 | 国家加成：步兵建造时间倍率
BuildtimeUnitsMult | Country bonus: build-time multiplier for vehicles | 车辆建造时间倍率 | 国家加成：车辆建造时间倍率
BuildtimeAircraftMult | Country bonus: build-time multiplier for aircraft | 飞机建造时间倍率 | 国家加成：飞机建造时间倍率
BuildtimeBuildingsMult | Country bonus: build-time multiplier for buildings | 建筑建造时间倍率 | 国家加成：建筑建造时间倍率
BuildtimeDefensesMult | Country bonus: build-time multiplier for defences | 防御建造时间倍率 | 国家加成：防御建筑建造时间倍率
IncomeMult | Country bonus: ore income multiplier | 收入倍率 | 国家加成：矿石收入倍率
VeteranInfantry | Infantry types this country trains as veterans | 老兵步兵 | 此国家训练即为老兵的步兵类型
VeteranUnits | Vehicle types this country builds as veterans | 老兵车辆 | 此国家生产即为老兵的车辆类型
VeteranAircraft | Aircraft types this country builds as veterans | 老兵飞机 | 此国家生产即为老兵的飞机类型
IsMultiplay | Can be chosen in multiplayer | 可用于多人 | 可在多人游戏中选择
IsSmartAI | Uses the smarter AI | 智能 AI | 使用更聪明的 AI
HeapID | Index in its type list | 列表索引 | 在类型列表中的索引
AmbientDamage | Damage dealt to things near the line of fire | 附带伤害 | 对火线附近目标造成的伤害
Burst | Shots per volley | 连发数 | 每轮射击的发数
Bullet | Projectile type it fires | 抛射体 | 发射的抛射体类型
Attack | Damage per shot | 伤害 | 每发伤害
WarheadPtr | Warhead: how damage applies to each armour type | 弹头 | 弹头：伤害如何作用于各种装甲
ROF | Frames between shots (rate of fire) | 射速 | 两次射击之间的帧数（rate of fire）
Range | Range in leptons; 256 leptons are one cell | 射程 | 射程（细格）；256 细格为一格
MinimumRange | Closest range it can fire at | 最小射程 | 能开火的最近距离
IsRailgun | Railgun beam | 磁轨炮 | 磁轨炮光束
IsSonic | Sonic wave, as the Dolphin's | 声波 | 声波，如海豚的武器
IsElectric | Tesla bolt | 电击 | 磁暴电弧
IsLaser | Laser beam | 激光 | 激光束
IsMagBeam | Magnetron beam | 磁力光束 | 磁电坦克的光束
Suicide | Destroys the firer | 自毁 | 开火后自身被摧毁
FireWhileMoving | Can fire on the move | 移动射击 | 可以边移动边开火
Credits | Money available | 资金 | 可用资金
Power | Power produced | 电力 | 产生的电力
Drain | Power used | 耗电 | 消耗的电力
IsHuman | Controlled by a human player | 人类控制 | 由人类玩家控制
IsDefeated | Has lost | 已战败 | 已经失败
Buildings | Buildings this house owns | 建筑 | 此方拥有的建筑
ConYards | Construction yards this house owns | 建造厂 | 此方拥有的建造厂
Difficulty | AI difficulty | 难度 | AI 难度
"""

# English word -> Chinese, for names without a curated entry.
GLOSSARY_TEXT = r"""
is 是 | sound 声音 | to 到 | ai AI | unknown 未知 | anim 动画 | delay 延迟 | time 时间 | timer 计时器
fire 开火 | damage 伤害 | frame 帧 | infantry 步兵 | rate 速率 | radar 雷达 | target 目标 | count 数量
max 最大 | cell 格子 | unit 单位 | base 基地 | color 颜色 | last 上次 | index 索引 | bridge 桥
build 建造 | weapon 武器 | speed 速度 | type 类型 | offset 偏移 | light 光照 | power 电力 | crate 箱子
building 建筑 | voice 语音 | defense 防御 | rad 辐射 | aircraft 飞机 | attack 攻击 | start 开始
current 当前 | voxel 体素 | ion 离子 | coefficient 系数 | turret 炮塔 | frames 帧数 | radius 半径
repair 维修 | value 值 | name 名称 | on 开 | chrono 超时空 | tiberium 矿石 | mult 倍率 | in 在
warhead 弹头 | team 小队 | by 被 | disguise 伪装 | data 数据 | smoke 烟雾 | can 可以 | move 移动
level 等级 | money 资金 | mode 模式 | default 默认 | cannon 火炮 | ambient 环境 | jumpjet 喷射背包
has 有 | units 单位 | capture 占领 | drop 投放 | barrel 炮管 | laser 激光 | cost 造价 | game 游戏
height 高度 | use 使用 | range 射程 | player 玩家 | elite 精英 | rect 矩形 | waypoint 路径点
system 系统 | alt 备用 | special 特殊 | force 强制 | scenario 关卡 | deploy 部署 | ratio 比例
wall 墙 | buildings 建筑 | distance 距离 | bonus 奖励 | pixel 像素 | coord 坐标 | field 区域
strength 生命值 | house 所属方 | drain 吸取 | multiplier 倍率 | mission 任务 | quantity 数量
num 数量 | spawn 生成 | size 大小 | mp 多人 | message 消息 | veteran 老兵 | slave 奴隶 | open 打开
draw 绘制 | occupy 占据 | tint 着色 | growth 增长 | under 下方 | map 地图 | zone 区域
particle 粒子 | diplomacy 外交 | number 数字 | bias 加成 | death 死亡 | mind 心灵 | airstrike 空袭
factory 工厂 | threat 威胁 | iq 智商 | factor 系数 | bomb 炸弹 | event 事件 | owner 所属
allowed 允许 | shadow 阴影 | fog 迷雾 | duration 持续时间 | total 总计 | min 最小 | limit 上限
file 文件 | buffer 缓冲 | super 超级 | movie 影片 | nuke 核弹 | sight 视野 | heal 治疗 | debris 碎片
tech 科技 | gate 大门 | lightning 闪电 | refinery 精炼厂 | extra 额外 | state 状态 | line 线
control 控制 | coords 坐标 | stage 阶段 | flash 闪烁 | armor 装甲 | up 上 | owned 拥有
percent 百分比 | dominator 控制器 | harvester 采矿车 | self 自身 | gui 界面 | secret 秘密 | scan 扫描
primary 主要 | text 文本 | end 结束 | red 红 | controller 控制器 | ice 冰 | charge 充能 | pos 位置
off 关 | reveal 揭示 | bunker 碉堡 | enter 进入 | prerequisite 前提 | hover 悬浮 | cloak 隐形
reload 装填 | redraw 重绘 | houses 各方 | down 下 | active 活动 | ptr 指针 | object 物体
cursor 光标 | shroud 黑幕 | path 路径 | out 出 | no 无 | should 应该 | load 加载 | palette 调色板
immune 免疫 | scatter 散开 | point 点 | cells 格子 | local 本地 | initial 初始 | side 阵营
trap 陷阱 | change 改变 | weapons 武器 | loaded 已加载 | spy 间谍 | miner 矿车 | barracks 兵营
prism 光棱 | defenses 防御 | para 伞降 | engineer 工程师 | buildup 建造动画 | door 门 | firing 开火
flags 标志 | gap 裂缝 | visible 可见 | width 宽度 | id 编号 | next 下一个 | inf 步兵 | of 的
flag 标志 | copy 复制 | changed 已改变 | location 位置 | cameo 图标 | aux 辅助 | image 图像
normal 普通 | low 低 | credits 资金 | pip 指示点 | connection 连接 | cur 当前 | packet 数据包
port 端口 | trigger 触发 | psychic 心灵 | warp 扭曲 | beam 光束 | explosion 爆炸 | per 每
production 生产 | angle 角度 | spotlight 探照灯 | gdi 盟军 | nod 苏军 | third 第三 | allied 盟军
area 区域 | targeting 瞄准 | enemy 敌人 | pitch 俯仰 | gattling 加特林 | band 范围 | delta 变化量
was 曾 | green 绿 | topped 顶部 | transport 运输 | audio 音频 | me 我 | foundation 占地
grow 生长 | blink 闪烁 | animation 动画 | suspended 挂起 | vox 体素 | powered 通电 | leave 离开
loop 循环 | random 随机 | spread 扩散 | free 自由 | crush 碾压 | walls 墙 | center 中心
playing 播放中 | ally 盟友 | mcv 基地车 | war 战争 | starting 起始 | pod 舱 | weight 重量
veinhole 静脉坑 | maximum 最大 | planning 规划 | add 增加 | sinking 下沉 | iron 钢铁 | shield 护盾
misl 导弹 | guard 警戒 | soviet 苏军 | ivan 伊文 | effectiveness 效能 | locomotor 运动器
secondary 次要 | deploying 部署中 | facing 朝向 | built 已建造 | queue 队列 | from 来自
desired 期望 | render 渲染 | counter 计数 | remaining 剩余 | die 死亡 | overlay 覆盖物
elevation 海拔 | one 一 | just 刚 | not 不 | hold 保持 | detail 细节 | adjust 调整 | flaming 燃烧
ore 矿石 | allocated 已分配 | rotate 旋转 | anti 反 | acceleration 加速度 | small 小 | shape 形状
scroll 滚动 | points 点数 | left 左 | sell 出售 | multiplayer 多人游戏 | players 玩家 | length 长度
score 分数 | difficulty 难度 | vein 静脉 | visceroid 变种怪 | ammo 弹药 | water 水 | close 关闭
controlled 受控 | support 支援 | condition 状态 | crew 乘员 | shake 震动 | rof 射速 | scorches 焦痕
helipad 停机坪 | yard 场 | minimum 最小 | pulse 脉冲 | dumb 愚钝 | defensive 防御性 | speak 说话
buildtime 建造时间 | disable 禁用 | as 作为 | for 用于 | anims 动画 | infiltrated 被渗透
preferred 首选 | nav 导航 | screen 屏幕 | tac 战术 | ui 界面 | class 类 | velocity 速度
ground 地面 | blue 蓝 | attached 附着 | custom 自定义 | parachute 降落伞 | explode 爆炸
trailer 尾迹 | land 陆地 | tube 隧道 | ready 就绪 | old 旧 | recharge 充能 | suspend 挂起
click 点击 | queued 排队 | step 步 | radial 径向 | alternate 备用 | theater 地形 | new 新
firestorm 火风暴 | trail 尾迹 | table 表 | temporal 时空 | process 处理 | my 我的 | lock 锁定
source 来源 | mouse 鼠标 | check 检查 | following 跟随 | pending 待处理 | crates 箱子 | init 初始化
node 节点 | string 字符串 | filename 文件名 | list 列表 | overflow 溢出 | short 短 | allies 盟友
home 家 | select 选择 | over 超过 | cap 上限 | counts 计数 | lighting 光照 | loc 位置 | the 该
destroy 摧毁 | large 大 | amount 数量 | berzerk 狂暴 | mutate 变异 | create 创建 | yuri 尤里
sat 卫星 | upgrade 升级 | undeploy 收起 | activate 激活 | overload 过载 | camera 摄像机
blast 冲击 | bolt 电弧 | dest 目的地 | placement 放置 | curtain 幕 | modifier 修正
probability 概率 | tree 树 | missile 导弹 | stages 阶段 | back 后 | tesla 磁暴 | prediction 预测
aa 防空 | naval 海军 | blackout 停电 | occupant 进驻者 | patrol 巡逻 | increment 增量
survivor 幸存者 | prone 卧倒 | kill 击杀 | destroyer 驱逐舰 | electric 电 | all 全部
crashing 坠毁 | resource 资源 | air 空中 | be 被 | generator 产生器 | recalc 重新计算
requires 需要 | stolen 被偷 | travel 行进 | roof 屋顶 | cash 现金 | vehicle 车辆 | totals 总计
destroyed 被摧毁 | factories 工厂 | being 正在 | tactical 战场 | rubble 废墟 | selectable 可选
movement 移动 | direction 方向 | translucency 半透明 | selected 已选 | falling 下落 | objects 物体
sensors 传感器 | brightness 亮度 | tile 地块 | visibility 可见度 | surface 表面 | damaged 受损
veins 静脉 | emp 电磁脉冲 | needs 需要 | sidebar 侧栏 | tab 标签页 | linked 链接 | delete 删除
when 当 | stop 停止 | bounce 弹跳 | demand 需求 | big 大 | convert 转换 | paused 暂停 | bullet 子弹
skip 跳过 | invisible 隐形 | rotation 旋转 | proximity 接近 | altitude 高度 | head 头部
column 列 | colors 颜色 | win 胜利 | yellow 黄 | background 背景 | tracking 追踪 | scale 缩放
array 数组 | place 放置 | adjacency 相邻 | play 播放 | slot 槽 | sync 同步 | chat 聊天 | record 记录
protect 保护 | wait 等待 | keep 保持 | alive 存活 | override 覆盖 | master 主 | disk 磁盘
teams 小队 | human 人类 | lose 失败 | global 全局 | cargo 货物 | only 仅 | campaign 战役
locked 锁定 | easy 简单 | combat 战斗 | wood 树木 | detect 探测 | weather 天气 | second 第二
turn 转向 | cloaking 隐形 | ship 舰船 | credit 资金 | tracked 履带 | fall 下落 | plant 工厂
computer 电脑 | pad 平台 | far 远 | approach 接近 | detection 探测 | auto 自动 | thief 窃贼
chance 几率 | stray 偏离 | blockage 阻挡 | direct 直接 | rocking 摇晃 | passive 被动
parasite 寄生 | burst 连发 | outer 外部 | omni 全向 | launch 发射 | terrain 地形 | walk 行走
idle 空闲 | abilities 能力 | dock 停靠 | powers 供电 | rating 评级 | natural 自然 | dropship 运输舰
half 一半 | exit 出口 | produce 生产 | fence 围栏 | charged 已充能 | discovered 已发现 | lost 丢失
spied 被侦察 | structure 建筑 | vector 向量 | mega 主 | manager 管理器 | zoom 缩放 | first 第一
matrix 矩阵 | disabled 已禁用 | label 标签 | gas 毒气 | position 位置 | health 生命值 | limbo 地图外
layer 图层 | fogged 被迷雾覆盖 | deck 甲板 | smudge 污迹 | occupied 被占据 | site 地点
intensity 强度 | adjacent 相邻 | action 动作 | shell 炮弹 | against 对 | show 显示 | manual 手动
scout 侦察 | member 成员 | creation 创建 | full 满 | moving 移动中 | balance 余额 | item 项
report 报告 | hide 隐藏 | flat 平坦 | psi 心灵 | warning 警告 | remove 移除 | alpha 透明度
charger 充能 | graphic 图像 | arctic 雪地 | art 美术 | crushable 可碾压 | indicator 指示器
high 高 | shrapnel 弹片 | edge 边缘 | view 视图 | beacon 信标 | options 选项 | enable 启用
debug 调试 | emergency 紧急 | host 主机 | network 网络 | error 错误 | destruction 摧毁 | harv 采矿车
truce 停战 | description 描述 | pause 暂停 | briefing 简报 | carry 携带 | train 训练 | triggers 触发
fade 淡出 | title 标题 | started 已开始 | tunnel 隧道 | behind 后方 | track 轨道 | impact 撞击
slaves 奴隶 | grinder 回收站 | bio 生化 | reactor 反应炉 | plane 飞机 | types 类型 | sounds 声音
cliff 悬崖 | construction 建造 | storm 风暴 | flight 飞行 | gates 大门 | wounded 受伤 | purifier 精炼器
technician 技师 | flame 火焰 | projectile 抛射体 | detonate 引爆 | grey 灰 | spark 火花
airstrip 跑道 | increase 增加 | threshold 阈值 | capacity 容量 | berserk 狂暴 | sonic 声波
poison 毒 | assault 突击 | radiation 辐射 | inner 内部 | rotor 旋翼 | airport 机场 | harvest 采矿
destination 目的地 | ring 环 | unloading 卸载中 | hunt 搜索 | recoil 后坐 | crash 坠毁
jump 跳跃 | jet 喷射 | cache 缓存 | gain 增益 | occupants 进驻者 | silo 发射井 | cloning 复制
absorb 吸收 | unload 卸载 | tank 坦克 | deployed 已部署 | captured 被占领 | killed 被击杀
passenger 乘客 | storage 存储 | targets 目标 | dirty 已修改 | prev 上一个 | origin 原点
display 显示 | cloaked 已隐形 | ramp 斜坡 | invalid 无效 | defend 防守 | script 脚本 | risk 风险
reinforcement 增援 | original 原始 | meteor 流星 | chain 连锁 | reaction 反应 | turrets 炮塔
barrels 炮管 | stealthy 隐身 | gravity 重力 | armed 武装 | flak 高射炮 | cluster 集束
detonation 爆炸 | fuse 引信 | bright 明亮 | update 更新 | countdown 倒计时 | complete 完成
kills 击杀数 | wins 胜场 | losses 败场 | skirmish 遭遇战 | save 保存 | version 版本 | enabled 已启用
truck 卡车 | install 安装 | alliance 联盟 | spawns 子单位 | particles 粒子 | rubber 橡胶 | true 真
address 地址 | edit 编辑 | par 标准 | iter 迭代 | fudge 修正 | router 路由器 | brief 简报 | guy 人员
kick 踢出 | net 网络 | slots 槽位 | con 建造 | occupier 进驻者 | present 存在 | pre 前 | post 后
middle 中间 | vel 速度 | if 如果 | subject 对象 | subzone 子区域 | idx 索引 | lan 局域网 | ahead 前方
modem 调制解调器 | call 呼叫 | allowable 允许的 | bkgd 背景 | dir 方向 | img 图像 | ifv 多功能步兵车
do 执行 | again 再次 | at 在 | wobbles 摇摆 | two 二 | too 过于 | divisor 除数 | rocker 摇摆器
systems 系统 | pivot 枢轴 | nodes 节点 | sticky 固定 | accum 累计 | drawer 绘制器 | covering 覆盖
redraws 重绘 | here 此处 | mapped 已映射 | this 此 | flagged 已标记 | vertical 垂直 | charging 充能中
disableable 可禁用 | been 已 | altered 已改变 | expire 过期 | double 双倍 | lib 库 | once 一次
airburst 空爆 | rot 旋转 | course 航向 | closure 关闭 | recorded 已记录 | stack 堆栈 | dragged 拖动
zones 区域 | entry 条目 | send 发送 | ticks 刻 | precalc 预计算 | stats 统计 | squad 小队 | vote 投票
who 谁 | messages 消息 | taunts 嘲讽 | games 游戏 | meta 元 | phone 电话 | serial 串口 | strings 字符串
latency 延迟 | pairs 对 | response 响应 | print 打印 | correction 纠正 | command 命令 | rights 权限
buf 缓冲 | char 字符 | bases 基地 | csf 字符串表 | maximums 最大值 | bit 位 | dig 挖掘 | button 按钮
combo 组合 | sensor 传感器 | cheer 欢呼 | lets 允许 | perma 永久 | invoke 调用 | proc 处理
deviation 偏差 | suppression 压制 | durations 持续时间 | sparking 火花 | multiple 多个 | var 变量
boost 加速 | explosive 爆炸性 | incoming 来袭 | generic 通用 | uphill 上坡 | downhill 下坡
wheeled 轮式 | const 常量 | amer 美国 | sov 苏联 | pick 拾取 | mark 标记 | shp SHP图像 | turbo 涡轮
fraction 比例 | delays 延迟 | plug 插件 | temple 神庙 | purifiers 精炼器 | autocreate 自动创建
threshhold 阈值 | long 长 | weed 杂草 | paranoid 多疑 | builds 建造 | twinkle 闪烁 | tilt 倾斜
deform 变形 | organic 有机 | distributed 分散 | carryall 运输机 | equipped 已装备 | fly 飞行
pips 指示点 | spray 喷射 | readiness 就绪度 | friendlies 友军 | stupid 愚蠢 | alternative 替代
flh 开火偏移 | clear 清除 | repairable 可维修 | crusher 碾压者 | reselect 重新选择 | limboed 移出地图
regen 再生 | cat 类别 | working 工作中 | face 面向 | bib 地基 | eligible 符合条件 | delayed 延迟的
weeder 除草 | beneath 下方 | docks 停靠点 | comment 评论 | deployer 部署者 | non 非 | look 查看
values 值 | now 现在 | try 尝试 | attacked 被攻击 | rotating 旋转中 | warped 被扭曲 | rotated 已旋转
sideways 侧向 | forwards 前向 | counted 已计入 | already 已经 | recruitable 可招募 | manipulated 被操纵
graphics 图像 | row 行 | repaint 重绘 | drift 漂移 | precise 精确 | advance 前进 | below 下方
saved 已保存 | submitted 已提交 | stamp 戳 | it 它 | passability 通行性 | fx 特效 | heights 高度
sub 子 | plot 绘制 | gaps 裂缝 | traversable 可通行 | east 东 | west 西 | overshadowed 被遮挡
predicted 预测的 | affected 受影响 | horizontal 水平 | got 得到 | impatient 不耐烦 | dependent 依赖
tripped 已触发 | closest 最近 | done 完成 | regrouping 重组 | forced 强制 | reforming 重新编组
lagging 落后 | assigned 已分配 | succeeded 成功 | different 不同 | crumbling 崩塌 | seperation 分离
elasticity 弹性 | sort 排序 | make 制作 | unused 未使用 | em 电磁 | wol 西木在线 | grow 生长
"""

ABBREVIATIONS = {
    "rof": "rate of fire", "ai": "AI", "iq": "AI skill level", "mp": "multiplayer", "mcv": "MCV",
    "aa": "anti-air", "emp": "EMP", "gdi": "Allied", "nod": "Soviet", "flh": "forward/lateral/height offset",
    "inf": "infantry", "misl": "missile", "harv": "harvester", "tac": "tactical", "nav": "navigation",
    "pos": "position", "ptr": "pointer", "cur": "current", "dest": "destination", "loc": "location",
    "num": "number", "mult": "multiplier", "max": "maximum", "min": "minimum", "alt": "alternate",
    "aux": "auxiliary", "vox": "voxel", "rad": "radiation", "ui": "interface", "gui": "interface",
}


def _parse():
    curated = {}
    for line in CURATED_TEXT.strip().splitlines():
        parts = [p.strip() for p in line.split("|")]
        if len(parts) >= 3:
            curated.setdefault(parts[0], (parts[1], parts[2], parts[3] if len(parts) > 3 else ""))
    glossary = {}
    for entry in re.split(r"[|\n]", GLOSSARY_TEXT):
        words = entry.split()
        if len(words) >= 2:
            glossary[words[0].lower()] = words[1]
    return curated, glossary


CURATED, GLOSSARY = _parse()
WORD_RE = re.compile(r"[A-Z]+(?![a-z])|[A-Z]?[a-z]+|\d+")


def words(name):
    return WORD_RE.findall(name)


def describe(name, language):
    """(short name, explanation) for a property in language, or None for rows that are not fields."""
    if not name or name.startswith(("[", "<", "(", "*")):
        return None
    if name.startswith(("unknown", "Unknown", "unused", "Unused")):
        return ("未知" if language == "zh" else "unknown",
                "用途尚未查明" if language == "zh" else "purpose not yet identified")
    entry = CURATED.get(name)
    if entry is not None:
        english, chinese, chinese_note = entry
        if language == "en":
            return (" ".join(words(name)), english)
        return (chinese, chinese_note or chinese)
    parts = words(name)
    if not parts:
        return None
    if language == "en":
        expanded = [ABBREVIATIONS.get(p.lower(), p.lower()) for p in parts if p.lower() != "is"]
        text = " ".join(expanded).strip()
        if parts[0] == "Is" and text:
            text = "whether " + text
        return (" ".join(parts), text[:1].upper() + text[1:] if text else "")
    out = []
    for p in parts:
        word = GLOSSARY.get(p.lower())
        if word is None:
            out.append(p)
        else:
            out.append(word)
    if parts[0] == "Is":
        out = ["是否"] + out[1:]
    text = ""
    for piece in out:
        if text and piece.isascii() and text[-1:].isascii():
            text += " "
        text += piece
    return (text, text)


def label(name, language):
    """The text for the description column: explanation in English, name and note in Chinese."""
    described = describe(name, language)
    if described is None:
        return ""
    short, note = described
    if language == "en":
        return note
    return short if note == short else "%s：%s" % (short, note)
