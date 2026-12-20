# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright 2026 ra2-decomp contributors

"""English and Chinese names for the inspector: interface text and the game's INI identifiers.

GAME maps an INI identifier (rulesmd.ini section name) to (English name, Chinese name, English
note, Chinese note). The notes explain identifiers whose spelling does not say what they are.
"""

LANGUAGES = ("en", "zh")

UI = {
    "title": ("RA2 inspector", "红警2 检查器"),
    "add": ('Add global, or "0xADDRESS TypeName":', '添加全局变量，或 "0x地址 类型名"：'),
    "live": ("Live", "实时"),
    "refresh": ("Refresh", "刷新"),
    "language": ("中文", "English"),
    "name": ("Name", "名称"),
    "type": ("Type", "类型"),
    "value": ("Value", "值"),
    "address": ("Address", "地址"),
    "copy_name": ("Copy name", "复制名称"),
    "copy_all": ("Copy all columns", "复制所有列"),
    "copy_value": ("Copy value", "复制值"),
    "copy_address": ("Copy address", "复制地址"),
    "copy_type": ("Copy type", "复制类型"),
    "pin": ("Pin as root", "固定为根节点"),
    "frame": ("frame", "帧"),
    "pid": ("pid", "进程"),
    "mismatch": ("WARNING: the running game is a different build than",
                 "警告：正在运行的游戏与此文件不是同一次构建："),
    "preview": ("Preview", "预览"),
    "cameo": ("Cameo", "图标"),
    "live_view": ("On screen", "游戏画面"),
    "off_screen": ("(not on screen)", "（不在画面内）"),
    "nothing": ("Select a row to preview it.", "选择一行以预览。"),
    "description": ("Description", "说明"),
    "base_class": ("base class", "基类"),
    "all_properties": ("All properties", "全部属性"),
    "Game": ("Game", "游戏"),
    "Objects": ("Objects", "对象"),
    "Types": ("Types", "类型"),
}

FACTS = {
    "kind": ("Class", "类"),
    "id": ("ID", "标识"),
    "ui_name": ("In-game name", "游戏内名称"),
    "owner": ("Owner", "所属"),
    "health": ("Health", "生命值"),
    "position": ("Position (leptons)", "位置（细格）"),
    "cell": ("Cell", "格子"),
    "mission": ("Mission", "任务"),
    "veterancy": ("Experience", "经验"),
    "selected": ("Selected", "已选中"),
    "in_limbo": ("In limbo (off map)", "不在地图上"),
    "target": ("Target", "目标"),
    "ammo": ("Ammo", "弹药"),
    "speed_factor": ("Current speed", "当前速度"),
    "group": ("Team number", "编队"),
    "doing": ("Animation", "动作"),
    "bstate": ("Building state", "建筑状态"),
    "mind_controlled_by": ("Mind controlled by", "被心灵控制者"),
    "cost": ("Cost", "造价"),
    "max_strength": ("Strength", "生命值上限"),
    "armor": ("Armor", "装甲"),
    "speed": ("Speed", "速度"),
    "sight": ("Sight", "视野"),
    "tech_level": ("Tech level", "科技等级"),
    "passengers": ("Passengers", "载员"),
    "primary": ("Primary weapon", "主武器"),
    "secondary": ("Secondary weapon", "副武器"),
    "voxel": ("Voxel model", "体素模型"),
    "country": ("Country", "国家"),
    "name": ("Name", "名称"),
    "human": ("Human player", "人类玩家"),
    "credits": ("Credits", "资金"),
    "power": ("Power / drain", "电力 / 耗电"),
    "buildings": ("Buildings", "建筑数"),
    "conyards": ("Construction yards", "建造厂数"),
    "defeated": ("Defeated", "已战败"),
    "damage": ("Damage", "伤害"),
    "rof": ("Reload (frames)", "装填（帧）"),
    "range": ("Range (cells)", "射程（格）"),
    "warhead": ("Warhead", "弹头"),
    "projectile": ("Projectile", "抛射体"),
    "value": ("Value", "值"),
}

WORDS = {
    "rookie": ("rookie", "新兵"),
    "veteran": ("veteran", "老兵"),
    "elite": ("elite", "精英"),
    "true": ("yes", "是"),
    "false": ("no", "否"),
}

MISSIONS = {
    "SLEEP": "休眠", "ATTACK": "攻击", "MOVE": "移动", "QMOVE": "排队移动", "RETREAT": "撤退",
    "GUARD": "警戒", "STICKY": "坚守", "ENTER": "进入", "CAPTURE": "占领", "EATEN": "被吞噬",
    "HARVEST": "采矿", "AREA_GUARD": "区域警戒", "RETURN": "返回", "STOP": "停止",
    "AMBUSH": "伏击", "HUNT": "搜索歼灭", "UNLOAD": "卸载", "SABOTAGE": "破坏",
    "CONSTRUCTION": "建造中", "SELLING": "出售中", "REPAIR": "维修", "RESCUE": "救援",
    "MISSILE": "导弹", "HARMLESS": "无害", "OPEN": "打开", "PATROL": "巡逻",
    "PARADROP_APPROACH": "伞降接近", "PARADROP_OVERFLY": "伞降飞越", "WAIT": "等待",
    "AREA_GUARD_ATTACK": "区域警戒攻击", "SPYPLANE_APPROACH": "侦察机接近",
    "SPYPLANE_OVERFLY": "侦察机飞越",
}

# (English name, Chinese name, English note, Chinese note)
GAME = {
    # Countries (HouseTypes) and the side they belong to
    "Americans": ("America", "美国", "Allied country", "盟军国家"),
    "Alliance": ("Korea", "韩国", "Allied country; the INI name is Alliance", "盟军国家；INI 名为 Alliance"),
    "French": ("France", "法国", "Allied country", "盟军国家"),
    "Germans": ("Germany", "德国", "Allied country", "盟军国家"),
    "British": ("Great Britain", "英国", "Allied country", "盟军国家"),
    "Africans": ("Libya", "利比亚", "Soviet country; the INI name is Africans", "苏军国家；INI 名为 Africans"),
    "Arabs": ("Iraq", "伊拉克", "Soviet country; the INI name is Arabs", "苏军国家；INI 名为 Arabs"),
    "Confederation": ("Cuba", "古巴", "Soviet country; the INI name is Confederation",
                      "苏军国家；INI 名为 Confederation"),
    "Russians": ("Russia", "俄罗斯", "Soviet country", "苏军国家"),
    "YuriCountry": ("Yuri", "尤里", "Yuri's faction", "尤里阵营"),
    "Neutral": ("Neutral", "中立", "owner of civilian objects", "平民物体的所属方"),
    "Special": ("Special", "特殊", "owner of map objects that belong to no one", "不属于任何人的地图物体的所属方"),
    "<human player>": ("Human player", "人类玩家", "the house the player controls", "玩家控制的一方"),
    "Computer": ("Computer", "电脑", "a computer-controlled house", "电脑控制的一方"),

    # Infantry
    "E1": ("GI", "美国大兵", "Allied basic infantry (E1 = infantry type 1)", "盟军基础步兵（E1 即 1 号步兵）"),
    "E2": ("Conscript", "动员兵", "Soviet basic infantry (E2 = infantry type 2)", "苏军基础步兵（E2 即 2 号步兵）"),
    "GGI": ("Guardian GI", "重装大兵", "Allied anti-tank infantry", "盟军反坦克步兵"),
    "ENGINEER": ("Engineer", "盟军工程师", "Allied engineer: captures and repairs buildings", "盟军工程师：占领和修理建筑"),
    "SENGINEER": ("Engineer", "苏军工程师", "Soviet engineer (S = Soviet)", "苏军工程师（S 即 Soviet）"),
    "YENGINEER": ("Engineer", "尤里工程师", "Yuri engineer (Y = Yuri)", "尤里工程师（Y 即 Yuri）"),
    "JUMPJET": ("Rocketeer", "火箭飞行兵", "Allied flying infantry", "盟军飞行步兵"),
    "SPY": ("Spy", "间谍", "Allied infiltrator", "盟军渗透单位"),
    "GHOST": ("Navy SEAL", "海豹部队", "Allied commando", "盟军突击队"),
    "TANY": ("Tanya", "谭雅", "Allied hero commando", "盟军英雄突击队"),
    "CLEG": ("Chrono Legionnaire", "超时空军团兵", "Allied infantry that erases targets from time",
             "将目标从时间中抹去的盟军步兵"),
    "SNIPE": ("Sniper", "狙击手", "British special infantry", "英国特色步兵"),
    "CCOMAND": ("Chrono Commando", "超时空突击队", "Allied special commando", "盟军特殊突击队"),
    "PTROOP": ("Psi-Commando", "心灵突击队", "Soviet special commando", "苏军特殊突击队"),
    "ADOG": ("Attack Dog", "盟军警犬", "Allied dog (A = Allied)", "盟军警犬（A 即 Allied）"),
    "DOG": ("Attack Dog", "苏军警犬", "Soviet attack dog", "苏军警犬"),
    "SHK": ("Tesla Trooper", "磁暴步兵", "Soviet shock trooper (SHK = shock)", "苏军电击步兵（SHK 即 shock）"),
    "FLAKT": ("Flak Trooper", "防空步兵", "Soviet anti-air infantry", "苏军防空步兵"),
    "TERROR": ("Terrorist", "恐怖分子", "Cuban special infantry", "古巴特色步兵"),
    "DESO": ("Desolator", "辐射工兵", "Iraqi special infantry", "伊拉克特色步兵"),
    "IVAN": ("Crazy Ivan", "疯狂伊文", "Soviet bomb-planting infantry", "苏军安放炸弹的步兵"),
    "CIVAN": ("Chrono Ivan", "超时空伊文", "special Ivan that teleports", "可以超时空传送的伊文"),
    "BORIS": ("Boris", "鲍里斯", "Soviet hero commando", "苏军英雄突击队"),
    "YURI": ("Yuri Clone", "尤里复制人", "psychic infantry that mind-controls units", "心灵控制敌方单位的步兵"),
    "YURIPR": ("Yuri Prime", "尤里改", "Yuri's elite psychic (PR = Prime)", "尤里的精英心灵兵（PR 即 Prime）"),
    "INIT": ("Initiate", "尤里新兵", "Yuri basic infantry", "尤里基础步兵"),
    "VIRUS": ("Virus", "病毒狙击手", "Yuri sniper", "尤里狙击手"),
    "BRUTE": ("Brute", "狂兽人", "Yuri mutant melee infantry", "尤里变种近战步兵"),
    "SLAV": ("Slave", "奴隶", "worker from a Yuri slave miner", "尤里奴隶矿场的工人"),
    "CTECH": ("Technician", "技师", "civilian technician", "平民技师"),
    "CIV1": ("Civilian", "平民", "civilian variant 1", "平民样式 1"),
    "CIV2": ("Civilian", "平民", "civilian variant 2", "平民样式 2"),
    "CIV3": ("Civilian", "平民", "civilian variant 3", "平民样式 3"),
    "CIVA": ("Civilian", "平民", "civilian variant A", "平民样式 A"),
    "CIVB": ("Civilian", "平民", "civilian variant B", "平民样式 B"),
    "CIVC": ("Civilian", "平民", "civilian variant C", "平民样式 C"),
    "EINS": ("Einstein", "爱因斯坦", "campaign character", "战役人物"),
    "PRES": ("President", "总统", "campaign character", "战役人物"),
    "RMNV": ("Romanov", "罗曼诺夫", "Soviet premier, campaign character", "苏联总理，战役人物"),

    # Vehicles
    "AMCV": ("Allied MCV", "盟军基地车", "Mobile Construction Vehicle; deploys into a construction yard",
             "机动建造车，展开为建造厂"),
    "SMCV": ("Soviet MCV", "苏军基地车", "Mobile Construction Vehicle; deploys into a construction yard",
             "机动建造车，展开为建造厂"),
    "PCV": ("Yuri MCV", "尤里基地车", "Yuri's construction vehicle", "尤里的建造车"),
    "CMIN": ("Chrono Miner", "超时空采矿车", "Allied ore miner that teleports home", "传送回基地的盟军采矿车"),
    "HARV": ("War Miner", "武装采矿车", "Soviet armed ore miner (HARV = harvester)", "苏军武装采矿车（HARV 即 harvester）"),
    "SMIN": ("Slave Miner", "奴隶矿场", "Yuri mobile refinery", "尤里的移动精炼厂"),
    "MTNK": ("Grizzly Battle Tank", "灰熊坦克", "Allied main tank (MTNK = medium tank)", "盟军主战坦克（MTNK 即中型坦克）"),
    "HTNK": ("Rhino Tank", "犀牛坦克", "Soviet main tank (HTNK = heavy tank)", "苏军主战坦克（HTNK 即重型坦克）"),
    "APOC": ("Apocalypse Tank", "天启坦克", "Soviet super-heavy tank", "苏军超重型坦克"),
    "LTNK": ("Lasher Tank", "狂风坦克", "Yuri light tank (LTNK = light tank)", "尤里轻型坦克（LTNK 即轻型坦克）"),
    "FV": ("IFV", "多功能步兵车", "Allied infantry fighting vehicle; its weapon depends on the passenger",
           "盟军步兵战车，武器随乘员改变"),
    "FTRK": ("Flak Track", "防空履带车", "Soviet anti-air transport", "苏军防空运输车"),
    "V3": ("V3 Launcher", "V3火箭发射车", "Soviet long-range rocket artillery", "苏军远程火箭炮"),
    "DRON": ("Terror Drone", "恐怖机器人", "Soviet robot that attacks vehicles from inside", "从内部破坏车辆的苏军机器人"),
    "TTNK": ("Tesla Tank", "磁能坦克", "Soviet tank firing tesla bolts", "发射电弧的苏军坦克"),
    "DTRUCK": ("Demolition Truck", "自爆卡车", "Libyan special vehicle", "利比亚特色车辆"),
    "SREF": ("Prism Tank", "光棱坦克", "Allied artillery tank", "盟军炮击坦克"),
    "MGTK": ("Mirage Tank", "幻影坦克", "Allied tank disguised as a tree", "伪装成树的盟军坦克"),
    "TNKD": ("Tank Destroyer", "坦克杀手", "German special vehicle", "德国特色车辆"),
    "ROBO": ("Robot Tank", "机器人坦克", "Allied remote-controlled tank", "盟军遥控坦克"),
    "BFRT": ("Battle Fortress", "战斗要塞", "Allied heavy transport", "盟军重型运输车"),
    "YTNK": ("Gattling Tank", "盖特机炮坦克", "Yuri anti-air and anti-infantry tank", "尤里对空对步兵坦克"),
    "TELE": ("Magnetron", "磁电坦克", "Yuri tank that lifts vehicles", "举起车辆的尤里坦克"),
    "CAOS": ("Chaos Drone", "神经突击车", "Yuri vehicle releasing berserk gas", "释放狂暴毒气的尤里车辆"),
    "MIND": ("Mastermind", "精神控制车", "Yuri vehicle controlling many units", "控制多个单位的尤里车辆"),
    "LCRF": ("Amphibious Transport", "盟军两栖运输艇", "Allied hovercraft (LCRF = landing craft)",
             "盟军气垫船（LCRF 即登陆艇）"),
    "SAPC": ("Amphibious Transport", "苏军两栖运输艇", "Soviet amphibious transport (APC = armoured personnel carrier)",
             "苏军两栖运输车（APC 即装甲运兵车）"),
    "YHVR": ("Amphibious Transport", "尤里两栖运输艇", "Yuri hovercraft (HVR = hover)", "尤里气垫船（HVR 即 hover）"),
    "DEST": ("Destroyer", "驱逐舰", "Allied anti-submarine ship", "盟军反潜舰"),
    "AEGIS": ("Aegis Cruiser", "神盾巡洋舰", "Allied anti-air ship", "盟军防空舰"),
    "CARRIER": ("Aircraft Carrier", "航空母舰", "Allied ship launching hornets", "发射舰载机的盟军舰船"),
    "DLPH": ("Dolphin", "海豚", "Allied trained dolphin", "盟军训练的海豚"),
    "SUB": ("Typhoon Attack Sub", "台风级攻击潜艇", "Soviet submarine", "苏军潜艇"),
    "HYD": ("Sea Scorpion", "海蝎", "Soviet anti-air boat (HYD = hydrofoil)", "苏军防空艇（HYD 即水翼船）"),
    "DRED": ("Dreadnought", "无畏级战舰", "Soviet missile battleship", "苏军导弹战舰"),
    "SQD": ("Giant Squid", "巨型乌贼", "Soviet trained squid", "苏军训练的乌贼"),
    "BSUB": ("Boomer", "雷鸣潜艇", "Yuri missile submarine", "尤里导弹潜艇"),
    "CAR": ("Car", "轿车", "civilian vehicle", "平民车辆"),
    "BUS": ("School Bus", "校车", "civilian vehicle", "平民车辆"),
    "PICK": ("Pickup Truck", "皮卡", "civilian vehicle", "平民车辆"),
    "WINI": ("Winnebago", "房车", "civilian vehicle", "平民车辆"),
    "TRUCKA": ("Truck", "卡车", "civilian vehicle, variant A", "平民车辆，样式 A"),
    "TRUCKB": ("Truck", "卡车", "civilian vehicle, variant B", "平民车辆，样式 B"),

    # Aircraft
    "ORCA": ("Harrier", "入侵者战机", "Allied jet; the INI name comes from Tiberian Sun's Orca",
             "盟军战机；INI 名沿用泰伯利亚之日的 Orca"),
    "BEAG": ("Black Eagle", "黑鹰战机", "Korean special jet (BEAG = black eagle)", "韩国特色战机（BEAG 即 black eagle）"),
    "SHAD": ("Nighthawk Transport", "夜鹰直升机", "Allied stealth transport helicopter", "盟军隐形运输直升机"),
    "ZEP": ("Kirov Airship", "基洛夫空艇", "Soviet bomber airship (ZEP = zeppelin)", "苏军轰炸飞艇（ZEP 即齐柏林飞艇）"),
    "SCHP": ("Siege Chopper", "武装直升机", "Soviet helicopter that deploys as artillery", "可以部署为火炮的苏军直升机"),
    "DISK": ("Floating Disc", "镭射幽浮", "Yuri saucer that drains power and money", "吸取电力和资金的尤里飞碟"),
    "PDPLANE": ("Cargo Plane", "运输机", "drops paratroopers (PD = paradrop)", "投放伞兵（PD 即 paradrop）"),
    "V3ROCKET": ("V3 Rocket", "V3火箭", "the missile a V3 launcher fires", "V3 发射车发射的导弹"),
    "DMISL": ("Dreadnought Missile", "无畏级导弹", "the missile a Dreadnought fires", "无畏级战舰发射的导弹"),
    "CMISL": ("Boomer Missile", "雷鸣导弹", "the cruise missile a Boomer fires", "雷鸣潜艇发射的巡航导弹"),
    "HORNET": ("Hornet", "舰载机", "aircraft launched by a carrier", "航空母舰发射的飞机"),
    "ASW": ("Osprey", "鱼鹰反潜机", "Allied anti-submarine plane (ASW = anti-submarine warfare)",
            "盟军反潜机（ASW 即反潜作战）"),
    "SPYP": ("Spy Plane", "侦察机", "reveals an area of the map", "揭示地图的一片区域"),

    # Buildings. GA and NA come from Tiberian Sun's GDI and Nod; here they mark Allied and Soviet.
    "GACNST": ("Allied Construction Yard", "盟军建造厂", "builds structures (CNST = construction)", "建造建筑（CNST 即 construction）"),
    "NACNST": ("Soviet Construction Yard", "苏军建造厂", "builds structures (CNST = construction)", "建造建筑（CNST 即 construction）"),
    "YACNST": ("Yuri Construction Yard", "尤里建造厂", "builds structures (CNST = construction)", "建造建筑（CNST 即 construction）"),
    "GAPOWR": ("Power Plant", "盟军发电厂", "Allied power (POWR = power)", "盟军电力（POWR 即 power）"),
    "NAPOWR": ("Tesla Reactor", "磁能反应炉", "Soviet power", "苏军电力"),
    "NANRCT": ("Nuclear Reactor", "核子反应堆", "Soviet advanced power (NRCT = nuclear reactor)", "苏军高级电力（NRCT 即核反应堆）"),
    "YAPOWR": ("Bio Reactor", "生化反应炉", "Yuri power; infantry inside add power", "尤里电力；进入的步兵增加发电"),
    "GAREFN": ("Ore Refinery", "盟军矿石精炼厂", "processes ore into credits (REFN = refinery)", "把矿石加工为资金（REFN 即 refinery）"),
    "NAREFN": ("Ore Refinery", "苏军矿石精炼厂", "processes ore into credits (REFN = refinery)", "把矿石加工为资金（REFN 即 refinery）"),
    "YAREFN": ("Slave Miner (deployed)", "奴隶矿场（展开）", "a deployed Yuri slave miner", "展开后的尤里奴隶矿场"),
    "GAPILE": ("Barracks", "盟军兵营", "Allied infantry factory (GAPILE was GDI's barracks in Tiberian Sun)",
               "盟军步兵工厂（GAPILE 沿用泰伯利亚之日 GDI 兵营的名字）"),
    "NAHAND": ("Barracks", "苏军兵营", "Soviet infantry factory (HAND = hand of Nod, from Tiberian Sun)",
               "苏军步兵工厂（HAND 沿用泰伯利亚之日的 Hand of Nod）"),
    "YABRCK": ("Barracks", "尤里兵营", "Yuri infantry factory (BRCK = barracks)", "尤里步兵工厂（BRCK 即 barracks）"),
    "GAWEAP": ("War Factory", "盟军战车工厂", "builds vehicles (WEAP = weapons factory)", "生产车辆（WEAP 即武器工厂）"),
    "NAWEAP": ("War Factory", "苏军战车工厂", "builds vehicles (WEAP = weapons factory)", "生产车辆（WEAP 即武器工厂）"),
    "YAWEAP": ("War Factory", "尤里战车工厂", "builds vehicles (WEAP = weapons factory)", "生产车辆（WEAP 即武器工厂）"),
    "GAAIRC": ("Airforce Command HQ", "空指部", "Allied radar and aircraft pad (AIRC = air command)", "盟军雷达和停机坪（AIRC 即 air command）"),
    "AMRADR": ("American Airforce Command", "美国空指部", "America's airforce command with paradrops",
               "美国的空指部，提供伞兵"),
    "NARADR": ("Radar Tower", "苏军雷达", "Soviet radar (RADR = radar)", "苏军雷达（RADR 即 radar）"),
    "GAYARD": ("Naval Shipyard", "盟军船坞", "builds ships (YARD = shipyard)", "生产舰船（YARD 即船坞）"),
    "NAYARD": ("Naval Shipyard", "苏军船坞", "builds ships (YARD = shipyard)", "生产舰船（YARD 即船坞）"),
    "YAYARD": ("Submarine Pen", "尤里船坞", "builds Yuri ships", "生产尤里舰船"),
    "GADEPT": ("Service Depot", "盟军维修厂", "repairs vehicles (DEPT = depot)", "修理车辆（DEPT 即 depot）"),
    "NADEPT": ("Service Depot", "苏军维修厂", "repairs vehicles (DEPT = depot)", "修理车辆（DEPT 即 depot）"),
    "GATECH": ("Battle Lab", "盟军作战实验室", "unlocks advanced units (TECH = tech centre)", "解锁高级单位（TECH 即科技中心）"),
    "NATECH": ("Battle Lab", "苏军作战实验室", "unlocks advanced units (TECH = tech centre)", "解锁高级单位（TECH 即科技中心）"),
    "YATECH": ("Battle Lab", "尤里作战实验室", "unlocks advanced units (TECH = tech centre)", "解锁高级单位（TECH 即科技中心）"),
    "GAOREP": ("Ore Purifier", "矿石精炼器", "Allied building adding income (OREP = ore purifier)", "增加收入的盟军建筑（OREP 即 ore purifier）"),
    "NAINDP": ("Industrial Plant", "工业工厂", "Soviet building lowering vehicle cost (INDP = industrial plant)",
               "降低车辆造价的苏军建筑（INDP 即工业工厂）"),
    "NACLON": ("Cloning Vats", "复制中心", "Soviet building that copies trained infantry", "复制所训练步兵的苏军建筑"),
    "YACLON": ("Cloning Vats", "复制中心", "Yuri building that copies trained infantry", "复制所训练步兵的尤里建筑"),
    "YAGRND": ("Grinder", "部队回收站", "Yuri building that recycles units for credits", "回收单位换取资金的尤里建筑"),
    "YAGNTC": ("Genetic Mutator", "基因突变器", "Yuri superweapon turning infantry into brutes", "把步兵变为狂兽人的尤里超级武器"),
    "YAPPET": ("Psychic Dominator", "心灵控制器", "Yuri superweapon", "尤里超级武器"),
    "GACSPH": ("Chronosphere", "超时空传送仪", "Allied superweapon (CSPH = chronosphere)", "盟军超级武器（CSPH 即 chronosphere）"),
    "GAWEAT": ("Weather Control Device", "天气控制机", "Allied superweapon (WEAT = weather)", "盟军超级武器（WEAT 即 weather）"),
    "NAMISL": ("Nuclear Missile Silo", "核弹发射井", "Soviet superweapon (MISL = missile)", "苏军超级武器（MISL 即 missile）"),
    "NAIRON": ("Iron Curtain", "铁幕装置", "Soviet superweapon", "苏军超级武器"),
    "GAPILL": ("Pillbox", "机枪碉堡", "Allied anti-infantry defence", "盟军反步兵防御"),
    "NALASR": ("Sentry Gun", "哨戒炮", "Soviet anti-infantry defence (LASR from Tiberian Sun's laser turret)",
               "苏军反步兵防御（LASR 沿用泰伯利亚之日的激光炮塔）"),
    "GASAM": ("Patriot Missile", "爱国者飞弹", "Allied anti-air defence (SAM = surface-to-air missile)",
              "盟军防空防御（SAM 即地对空导弹）"),
    "NAFLAK": ("Flak Cannon", "防空炮", "Soviet anti-air defence", "苏军防空防御"),
    "ATESLA": ("Prism Tower", "光棱塔", "Allied base defence (A = Allied counterpart of the Tesla coil)",
               "盟军基地防御（A 表示对应磁暴线圈的盟军版本）"),
    "TESLA": ("Tesla Coil", "磁暴线圈", "Soviet base defence", "苏军基地防御"),
    "GTGCAN": ("Grand Cannon", "巨炮", "French special defence", "法国特色防御"),
    "NABNKR": ("Battle Bunker", "战斗碉堡", "garrisoned defence (BNKR = bunker)", "可进驻的防御（BNKR 即 bunker）"),
    "NATBNK": ("Tank Bunker", "坦克碉堡", "Soviet bunker for one tank", "可容纳一辆坦克的苏军碉堡"),
    "GAGAP": ("Gap Generator", "裂缝产生器", "Allied building that hides an area under shroud", "用黑幕遮蔽一片区域的盟军建筑"),
    "NAPSIS": ("Psychic Sensor", "心灵感应器", "Soviet detector showing enemy plans", "显示敌军意图的苏军探测器"),
    "YAGGUN": ("Gattling Cannon", "盖特机炮", "Yuri anti-air and anti-infantry defence", "尤里对空对步兵防御"),
    "YAPSYT": ("Psychic Tower", "心灵塔", "Yuri defence that mind-controls units", "心灵控制单位的尤里防御"),
    "GASPYSAT": ("Spy Satellite Uplink", "间谍卫星", "Allied building revealing the whole map", "揭示整张地图的盟军建筑"),
    "GAWALL": ("Allied Wall", "盟军围墙", "wall segment", "墙段"),
    "NAWALL": ("Soviet Wall", "苏军围墙", "wall segment", "墙段"),
    "GAFWLL": ("Fortress Wall", "要塞围墙", "wall segment", "墙段"),
    "CAOILD": ("Oil Derrick", "油井", "civilian tech building giving income (OILD = oil derrick)",
               "提供收入的平民科技建筑（OILD 即 oil derrick）"),
    "CAHOSP": ("Hospital", "医院", "civilian tech building that heals infantry", "治疗步兵的平民科技建筑"),
    "CAMACH": ("Machine Shop", "机械商店", "civilian tech building that repairs vehicles", "修理车辆的平民科技建筑"),
    "CAAIRP": ("Airport", "机场", "civilian tech building giving paradrops", "提供伞兵的平民科技建筑"),
    "CAPOWR": ("Power Plant", "科技电厂", "civilian tech power plant", "平民科技电厂"),
    "CAOUTP": ("Outpost", "科技前哨站", "civilian tech building", "平民科技建筑"),
    "CASLAB": ("Secret Lab", "秘密实验室", "civilian tech building unlocking a unit", "解锁一种单位的平民科技建筑"),
}


def tr(table, key, language):
    entry = table.get(key)
    if entry is None:
        return key
    return entry[LANGUAGES.index(language)]


def game_name(ident, language):
    """The translated name of an INI identifier, or None when it is unknown."""
    entry = GAME.get(ident)
    if entry is None:
        return None
    return entry[0] if language == "en" else entry[1]


def game_note(ident, language):
    entry = GAME.get(ident)
    if entry is None:
        return None
    return entry[2] if language == "en" else entry[3]


def annotate(value, language):
    """Appends a // comment naming every known identifier quoted in value."""
    if not value or '"' not in value:
        return value
    import re
    comments = []
    for ident in re.findall(r'"([^"]+)"', value):
        name = game_name(ident, language)
        if name is None:
            continue
        note = game_note(ident, language)
        if language == "en":
            comments.append("%s: %s" % (name, note) if note else name)
        else:
            comments.append("%s：%s" % (name, note) if note else name)
    if not comments:
        return value
    return "%s    // %s" % (value, "; ".join(comments))


def mission(value, language):
    """MISSION_GUARD (5) -> 警戒 MISSION_GUARD (5) in Chinese; unchanged in English."""
    if language == "en" or not value or not value.startswith("MISSION_"):
        return value
    word = value.split(" ", 1)[0][len("MISSION_"):]
    name = MISSIONS.get(word)
    return "%s（%s）" % (value, name) if name else value
