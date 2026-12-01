# bigbighdemo

UE 5.8 第三人称 ARPG 战斗 Demo。当前包含角色 3C、GAS 分层动作、根运动技能、格挡与精确防御，以及挑空下劈派生和命中镜头反馈。

玩家初始能量为一格，默认约 33.3333 / 100；新生和点击“再战”后均如此。恰好一格按中档处理。Just 第四段动画成功启动后清空全部能量，命中不返能，保留启动时的伤害、攻速和刀光；第四段另有独立霸体，覆盖前摇、有效段和后摇，也能抵抗 Boris 下砸的受击打断。仍正常扣血，致死伤害照常触发死亡，主动取消或动作结束时霸体立即结束；零能量普通格挡仍失效。

第四段真实命中先完整顿帧 0.38 秒，再将存活的 Boris 向后击飞，默认水平 6 米、抬高 1.2 米、飞行 0.82 秒，实际落地后恢复 0.60 秒；碰墙会缩短位移。最新规则见 [Just终结击飞与能量消耗](Docs/Just终结击飞与能量消耗.txt)。本轮编译、初始能量配置与 60 Hz 专项验证完成，共 **8 次场景运行、116 项检查通过、0 失败**；包含第四段实际爪击/下砸受伤不断招、结束后恢复普通受击、致死清理、主动取消与再战一格能量。当前汇总：`Saved/CodexEnemy/just-finisher-armor-summary.json`。

上一轮远击飞与清空能量版本的历史验证：Development Editor / Win64 编译成功，60 Hz 完整 9 场景、30 Hz 重点 5 场景，共 **230 项检查通过、0 失败**，覆盖真实连段、碰墙、消耗与取消、击杀后再战及右键弹反回归。这些结果不代替本轮初始能量和独立霸体验证。历史汇总：`Saved/CodexEnemy/just-finisher-launch-summary.json`。

当前攻击加入齐格飞式起手朝向辅助：优先主动锁定目标，无锁定时选择前方 7 米、左右各 60°内最近有效敌人；准备阶段短暂修正，出刀后固定方向。高能量普攻命中改为完全暂停自身蒙太奇与目标动画：首击 0.20 秒，普通后续 0.15 秒，Just 后续 0.25 秒，第四段收尾 0.38 秒，取值来自齐格飞 Demo 的对应招式。普通高能量霸体仍会被 Boris 下砸打断；第四段独立霸体按上述新规则处理。致死伤害正常触发死亡。规则与调参见 [Just转向顿帧与霸体](Docs/Just转向顿帧与霸体.txt)。

上一轮自动转向、完整顿帧与霸体版本的历史验证：编译与迁移完成，60 Hz 专项、原有连段/防御/再战回归和 30 Hz 重点复测合计 **47 场景、691 项检查通过，0 失败**。当时真实按键验证了锁定背后目标起手命中，以及 30 Hz 下在 Just 窗口后段连续确认第四段；这些结果不代替当前击飞与清空能量验证。历史汇总：`Saved/CodexEnemy/just-refinement-summary.json`。

能量分档 Just 普攻：低档保留原状；中档实际命中仍短暂慢放 0.13 秒。顿帧期间新按左键确认 Just，下一段普通连击命中回能由 4 提升至 8。前三段各自处于高档且连续完成三次 Just，可接第四段前冲挑斩；第四段采用上述远击飞与清空能量规则，替代初版 1.1 秒原地眩晕与基础回能。确认音效参考并复用本地 GrandBlueFantasyDemo 的齐格飞音效，判定依赖本项目实际命中顿帧。初版规则及版本说明见 [Just连击机制](Docs/Just连击机制.txt)。

能量为零时普通格挡不能免伤；限时弹反仍可使用。右键弹反奖励当前能量上限的 1/3，左键精准弹反直接补满，持续格挡仍正常消耗能量。

此前 Just 初版 Development Editor / Win64 构建成功：60 Hz 完整 19 场景和 30 Hz 重点 9 场景，合计 **410 项检查通过、0 失败**；8 段实际混音录音非静音且无削波。当时已验证未锁定/锁定第四段真实命中及眩晕、提前/延后/长按/连按处理、零能量防御、取消清理和死亡“再战”。历史汇总：`Saved/CodexEnemy/just-combat-summary.json`。

最新音效与键位版本：普通格挡、左键精准弹反和右键瞬时弹反成功均使用 `hitting-a-metal-object.mp3`；右键成功音量倍率 1.0，普通格挡为 0.85。左 Shift 改为翻滚，左 Ctrl 继续切换持续奔跑／行走。三段普攻出刀使用 `sword-saber-swing-in-the-air.mp3`，玩家实际造成伤害时使用 `instant-cut.mp3`（包括 F 与 Counter）。音量与替换入口见 [战斗音效替换](Docs/战斗音效替换.txt)，最新实战及混音报告见 `Saved/CodexEnemy/tap-audio-shift-summary.json`。

此前音效与键位版本 Development Editor / Win64 构建成功；9 个真实按键与有声实战场景、**105 项检查通过，0 失败**。右键弹反仅播放一次指定金属声，实际录音峰值高于普通格挡且无削波；Shift 长按只翻滚一次、松开重按可再次翻滚，Ctrl 持续奔跑／行走切换通过。

上一轮三种音效替换的 Development Editor / Win64 构建成功：7 个有声实战场景 75 项检查、防御与反击回归 115 项检查，合计 **190 项通过、0 失败**。6 段实际混音录音均有有效声音且无削波；另 1 个提前取消场景确认没有音频请求或误播。历史汇总 `Saved/CodexEnemy/user-audio-summary.json`。

此前右键弹反版本：所有Boris招式被右键弹反后统一中断，使用Knockback_Bwd向后击飞约260cm，真实落地后恢复。加入65ms顿帧与短暂特写；成功后1.15秒内按左键可发动一次现有F技能，按住或松开右键均可。F技能后摇可接移动、普攻或闪避/格挡。斩击线扩大并移至受击部位朝向镜头的外表面。该版本Development Editor / Win64构建成功，60Hz完整与30Hz重点实测合计19场景、**310项检查通过，0失败**。详见 [右键弹反击飞与技能派生](Docs/右键弹反击飞与技能派生.txt)，历史汇总 `Saved/CodexEnemy/tap-rework-summary.json`。

此前弹反输入与死亡结算版本：两种弹反从有效按键输入当刻开始判定，可在敌人实际命中时按下；左键基础窗口5帧，右键10帧。完整玩家死亡动画、灰阶胜负界面与“再战”重载；左Ctrl切换持续奔跑/行走，四向翻滚约0.85秒且全程无敌。这些功能保留。该版本当时25个PIE场景、220项检查通过，历史汇总 `Saved/CodexEnemy/contact-death-summary.json`。

玩家受到 Boris 普攻时播放完整全身轻受击，命中短停后实际退步100cm；其余六招逐档乘1.2，最强下砸约299cm，格挡与未格挡采用同一力度档位。退步不可被输入打断，支持预输入；没有新输入时完整播放受击恢复姿态。击飞只能在真正落地后取消，落地闪避立即接续，其余动作延迟 .18 秒。连续格挡镜头保持轻微拉近并同时容纳双方轮廓，交锋结束后平滑恢复。玩家血条位于左下角，格挡有大幅火花，玩家攻击命中敌人时产生随受击部位运动的不同方向斩击线。参数与复验入口见 [玩家受击取消与下砸追踪](Docs/玩家受击取消与下砸追踪.txt)。

Boris生命值1500，非普攻招式冷却5～15秒，从完成或被中断后计时。十连击与其他招式统一采用右键弹反击飞，不再续连或进入Recall瘫痪。左键精准弹反仍中断整套并在弹刀慢镜头后派生Counter；右键成功奖励存在时，左键优先发动F技能。右键有效窗口10帧、左键5帧，仍保留逐招怪物弹反通知。

左下角能量条：普攻命中+4（Just 加成下一段为+8）、左精准补满、右弹反+上限的1/3、格挡持续-4/秒、格挡受击-12。中档红色刀刃与拖尾、攻速+25%；高档叠加华丽刀光、伤害与受伤各+25%。移除常驻操作提示、VITALITY和Boris名字，保留血条。最新参数见 [Just连击机制](Docs/Just连击机制.txt)，旧版能量说明见 [能量与连续弹反](Docs/能量与连续弹反.txt)。逐招力度与冷却见 [Boris逐招平衡与弹反瘫痪](Docs/Boris逐招平衡与弹反瘫痪.txt)。

历史能量版本（本轮弹反输入时机与死亡结算之前）Development Editor / Win64 构建成功，当时 DLL 后 **1679 项检查通过、0 失败**：能量与特写158项、连续弹反62项、Recall恢复32项、敌人回归1312项、防御回归115项。历史汇总与构建校验值：`Saved/CodexEnemy/energy-feedback-summary.json`。其中部分同名报告已被最新专项验证覆盖，以本轮汇总为当前版本依据。

历史逐招平衡版本（新增能量之前）的 **1567项检查通过、0失败**：原生战斗1312项、30Hz实战115项、有声60Hz受击输入与连续格挡140项。另已验证七招完整力度表、十次连续弹反和左键中断派生。低帧率拳头触地漏判已修正。历史汇总：`Saved/CodexEnemy/boris-balance-summary.json`；生成入口：`Scripts/SamuraiEnemy/summarize_boris_balance.py`。

历史视频参考受击反馈版本（逐招力度、冷却与Recall瘫痪更新之前）：Development Editor / Win64 构建成功，**2230 项检查通过、0 失败**。包含38个带声音的完整实战场景、30帧重点复测、扩大判定前后的真实命中对比，以及右键连续弹反/左键中断派生。汇总：`Saved/CodexEnemy/reference-hit-summary.json`；重建汇总：`Scripts/SamuraiEnemy/summarize_reference_hit.py`。

历史稳定格挡构图与受击输入版本（本轮视频参考受击反馈之前）：Development Editor / Win64 构建成功，**1929 项检查通过、0 失败**；覆盖完整35个渲染PIE场景、30帧重点复测、原生战斗/格挡回归，以及十连击右键连续弹反和左键中断派生。只读资产审计通过。历史汇总：`Saved/CodexEnemy/guard-plateau-summary.json`，生成入口：`Scripts/SamuraiEnemy/summarize_guard_plateau.py`。

前一轮 Development Editor 构建及 **1618 项检查通过、0 失败**，覆盖新增16个实战场景、原生战斗与防御、十连击连续弹反和下砸三种防御；该记录对应空中恢复与镜头平滑更新前的版本。历史汇总：`Saved/CodexEnemy/player-impact-summary.json`。

历史空中恢复与镜头平滑版本 **1752 项检查通过、0 失败**，对应最新落地限制和稳定格挡平台之前的版本。历史汇总：`Saved/CodexEnemy/guard-camera-recovery-summary.json`。

Boris 使用遭遇、战术、招式阶段三层状态机，战斗方向参考《只狼》和《鬼武者：剑之道》的连续攻防。当前七招包含追步左右十连爪、加长远距飞扑、完整重爪及 Ultimate_LSA 腾空翻身下砸；AI 在可读延迟后回应已经发生的玩家动作。最新参数和验证入口见 [十连击与拳落地修订](Docs/Boris十连击与拳落地修订.txt)。游弋与根运动规则见 [动态游弋、Ultimate 下砸与锁定修订](Docs/Boris动态游弋与下砸修订.txt)。移动采用持续追踪、可被玩家主动逼近/后撤打断的较长游弋与共享步态；历史背景参见 [游弋与近身移动](Docs/Boris游弋与近身移动.txt)、[招式表现与动作响应](Docs/Boris招式表现与动作响应.txt) 和 [状态机合同](Docs/Boris状态机重构参考.txt)。

## 运行

开发环境为 Windows、Unreal Engine 5.8（本机验证版本 5.8.4），需要可编译 UE C++ 工程的 Visual Studio C++ 工具链。

本仓库使用 [Git LFS](https://docs.github.com/en/repositories/working-with-files/managing-large-files/about-git-large-file-storage) 保存动画、地图及其他 Unreal 资产。首次获取：

```powershell
git lfs install
git clone https://github.com/Stupdddddddd/bigbighdemo.git
cd bigbighdemo
git lfs pull
```

右键 `bigbighdemo.uproject` 生成 Visual Studio 工程，编译 `Development Editor / Win64`，再打开工程。也可在仓库根目录运行：

```powershell
$EngineRoot = 'D:\YourPath\UE_5.8'
$ProjectFile = (Resolve-Path '.\bigbighdemo.uproject').Path
& "$EngineRoot\Engine\Build\BatchFiles\Build.bat" bigbighdemoEditor Win64 Development "-Project=$ProjectFile" -WaitMutex -NoHotReloadFromIDE
& "$EngineRoot\Engine\Binaries\Win64\UnrealEditor.exe" $ProjectFile
```

编辑器和打包游戏默认进入 `/Game/SamuraiEnemy/Maps/L_BorisCombatArena`。在编辑器中打开工程后点击 Play。

## Boris 敌人练习场

打开 `/Game/SamuraiEnemy/Maps/L_BorisCombatArena` 后点击 Play。Paragon Boris 的六个原有招式使用动画根运动驱动实际胶囊，新增追步十连击用上半身攻击层叠加下半身导航跑步。普通轻击叠加全身抖动，保持敌人原本的移动与攻击；原有精防 Counter 与空中下劈保留。死亡后重新开始 PIE 可重置练习。

- 敌人蓝图：`/Game/SamuraiEnemy/Boris/BP_BorisEnemy`，可拖入有 NavMesh 的地图。
- 总配置：`DA_BorisEnemy`，调整生命值、感知、活动范围、移动速度、游弋和玩家行为观察。
- 七招配置：`DA_Boris_Probe`、`DA_Boris_DoubleClaw`、`DA_Boris_HeavyClaw`、`DA_Boris_LeapSlam`、`DA_Boris_LowGrab`、`DA_Boris_Pounce`、`DA_Boris_MarchingFlurry`，分别为试探、双爪、重爪、腾空翻身下砸、探身掏爪、远距飞扑和追步左右十连爪。
- **逐招精准弹反帧**：打开招式引用的蒙太奇，在 `Enemy Precision Parry Window` 通知区间上拖动起止位置。`Enemy Hit Window` 负责实际碰撞时段，两者独立；连击的每次挥击各有窗口。

HeavyClaw 使用完整 Primary_C（约1.699秒）；LeapSlam 使用完整 Ultimate_LSA 全姿态副本（约2.333秒）及250cm升降根运动。1.23秒开始检测实际右拳下降触地；以拳落点为中心同时触发280cm冲击、特效、重击声和0.24秒强短震。未防御伤害30、水平800/垂直760cm/s径向击飞倒地；普通格挡径向退步250cm/.35秒。精防窗口1.20–1.42秒，右键同中心1.5倍；触地前取消不留延迟冲击，触地时弹反保留同次地面反馈。

追步十连爪在480–650cm起招，左右各5击，未弹反时总长6.2秒。UpperBody层负责出拳，腿部按真实导航速度跑动；最高380cm/s，近身平滑减速，110cm内停步、128cm外追步。每击拥有独立命中/精防窗口。右键弹反成功后短暂后仰约.22秒、退步20cm，再接下一拳，可连续弹反；左键精准弹反仍打断整套并进入Counter派生。完整招式后的额外恢复计时保持不变，等待期间改为游弋。

LowGrab 伤害14，在自有动画0.18–0.48秒新增100cm前冲，起招距离225–265cm、参考250cm。Pounce 起招距离650–850cm、参考750cm、冷却6秒；完整RMB重新分段后约2.783秒，在自有副本新增650cm水平根曲线（含源轨迹终点651.665cm）。Pounce按起始距离一次锁定0.8–1.25的绝对根运动倍率，结束或取消恢复原值，不随玩家移动持续修正。两者未防御命中均走物理击飞、落地、起身；Pounce伤害30。两者普通Block请求后退 **200cm / 0.35秒**，遇墙截短。额外前冲是项目动作设计，供应商原资产不改写。

新按右键并进入有效格挡后开启 **0.30秒** Tap窗，由左键精防真实Active时长 **0.20秒 × 1.5** 派生；敌方每招右键窗口也以左键通知为中心扩宽1.5倍。正面120°内发生合格真实接触时，取消敌招、请求敌人退后48cm / 0.14秒，并播放0.30秒短反应，不扣敌人血、不自动Counter。持续按住为普通格挡；松开立即失去防御资格。

格挡起手有 **0.12秒最短动作保护**。保护内松开只保留短暂可见姿态，仍会被打中；重按复用动作、恢复普通格挡，不重开Tap。超过保护期再次起手才可获得新Tap。其他招普通Block默认请求玩家退后25cm / 0.12秒。右键格挡时按左键仍进入原有精防，成功后衔接Counter挑空下劈。 左键精防Active结束后仅保留.045秒短收势，随后接受移动、普攻、技能或回格挡；右键释放进入后摇即可接续，成功Counter的前摇/打击段保护仍保留。

普通追击500cm/s、接近420cm/s，使用持续目标路径；近身进入163cm、退出198cm，起招仍严格遵守各招 `MinRange / MaxRange`。完整Finisher后可游弋5–7秒，以220cm/s逐段靠近360cm半径；每段最多25°、径向调整60cm。同轮保持方向，受地形阻挡最多换边一次；玩家挤近130cm时侧移拉开空间。普通举盾不会截短游弋；玩家真实向内移动并进入210cm时，经0.15秒确认退出并恢复近身交锋；持续真实后撤0.20秒且离开近战带时，退出后选择合法追近招或持续追击。实际可利用的收招机会也能结束游弋，无需等满2.5秒。首次发现仍受视锥限制，已知交战目标在真实视线畅通时不会因为绕后而被遗忘。

四向Jog动画共用连续步态时钟，实际速度、方向和播放倍率经过短时平滑，真实启停使用不同阈值；攻击和击退根运动不驱动底层跑步。移动验收入口为 `RunBorisLocomotionValidation.ps1 -Case All`，另加 `-Capture` 生成独立连续画面；基线与修正报告分开保存，不能用过去仅检查朝向的Turning结果替代近身移动验收。

导航自身的到达容差为8cm，155cm仅是战术站位，避免路径中间拐点被误认为已接近玩家。Pressure被本Boss真实普通格挡且自然收招后，可用最多0.8秒压近到重招合法距离；仍按当前合法集合、冷却和权重选招。释放格挡、主动后撤、失视或超时结束该意图；没有可用近身重招时可转为游弋。每个已结束的格挡交锋只处理一次。

AI只观察可见的实际动作与位移：长守0.6秒、实际后撤超过60cm/s持续0.2秒，或实际攻击进入前摇/有效段/收招；随后再等待0.18–0.25秒。成熟事件只在安全边界提高合法重招、压制招或追近招的偏好，不能抢断承诺中的攻击。受击和格挡造成的退步不算主动后撤。阈值、权重、有效期位于 `DA_BorisEnemy` 的 `AI|Player Response`。

全身轻击反应默认8° / 0.24秒、根骨视觉横移2.5cm，不额外推动胶囊。玩家三段普攻真实命中低速为0.045 / 0.055 / 0.070秒。敌方逐招肉身命中低速时长/倍率为 Probe 0.045/0.18、DoubleClaw 0.055/0.14、HeavyClaw 0.10/0.10、LeapSlam 0.11/0.10、Pounce 0.10/0.10；LowGrab沿用默认0.055/0.12。只影响攻击者当前蒙太奇实例，到期恢复；空挥、免伤、格挡和Tap不触发这份低速。

F1显示遭遇/战术/执行阶段、转换原因、距离和防御窗口。详细时间轴、生命周期、参数及来源见 [框架文档](Docs/Boris敌人框架.txt) 和 [十连击与拳落地修订](Docs/Boris十连击与拳落地修订.txt)。

十连击连续弹反追加修订（2026-11-14）：构建通过，最终构建后重新验证 **1451项、0失败**。30/60/120限帧均能连续右键弹开全部十拳；左键精准弹反仍中断并进入Counter，后仰取消、原有六招、追步持续格挡也通过。运行 `Scripts/SamuraiEnemy/RunBorisComboDeflectionValidation.ps1` 可复验；参数与证据见 [十连击修订说明](Docs/Boris十连击与拳落地修订.txt)。

上一轮追步十连击与拳落地修订（2026-11-14）：构建通过，分项原生及渲染回归合计 **4340项、0失败**。十连击从600cm追近并完成左右交替接触，原.65秒恢复改为移动游弋；下砸真实径向击飞约4.58米、格挡退步2.50米；两种防御后摇开放接续，连续左键精防可缓存。验证范围与调参见 [说明](Docs/Boris十连击与拳落地修订.txt)，画面见 [结果图组](Docs/Screenshots/BorisExchange_Results.jpg)。

历史下砸落地反馈强化（2026-11-14，本次拳触地与径向冲击修订之前）：构建及最终30/60/120Hz、有声四结果渲染检查共3928项、0失败。实际伤害、击飞倒地、2米格挡退步、左右弹反、落地特效/音效/短震及取消清理通过。见[说明与调参](Docs/Boris下砸落地反馈.txt)、[四种结果图组](Docs/Screenshots/BorisSlamImpact_Results.jpg)。

上一轮动态游弋与Ultimate修订（2026-11-14，下砸反馈强化前）：Development Editor构建通过；最终DLL的30/60/120Hz原生及真实输入/画面检查共3681项、0失败。主动贴近/后撤响应分别0.186/0.265秒；保留5–7秒中立游弋。指定Ultimate_LSA完整播放、250cm真实胶囊升降、逐招弹反与空中清理通过。锁定/血条改为胸口/头部锚点并统一Canvas投影，已核对起落画面。见[最新说明](Docs/Boris动态游弋与下砸修订.txt)、[下砸图组](Docs/Screenshots/BorisUltimateLSA_Sequence.jpg)，最终汇总为`Saved/CodexEnemy/boris-adaptive-ultimate-summary.json`。

上一轮游弋与近身移动修订（2026-11-14，动态响应与Ultimate改动之前）：Development Editor 构建成功；最终 DLL 和 v2 参数资产后的30/60/120Hz原生、不中断真实输入、视线遮挡、导航、六招Tap、飞扑与动作响应检查共 **3736项、0失败**，独立连续画面另 **12项、0失败**。静止格挡40秒样本中，自然游弋占31.40%，完整两轮5.107/6.656秒；贴身样本包含9.148秒主动140cm内移动，未出现重复导航瞬停簇或反复假到达长停。12次真实Tap覆盖六招，玩家生命100；先前固定站位导致的近招覆盖缺失已通过真实W输入补齐，没有放宽六招断言或强制AI选招。连续画面与普通采样分开保留；这些检查不替代人工试玩对观感的判断。详见 [本轮移动说明、参考与验收](Docs/Boris游弋与近身移动.txt)，汇总位于 `Saved/CodexEnemy/boris-locomotion-validation-summary.json`。
上一轮六招表现与响应（2026-11-14，移动修订前的历史记录）已通过Development Editor构建、资产迁移，以及30/60/120Hz原生各1216项，合计 **3648项、0失败**。检查覆盖完整收招、真实接触、防御、击飞、根倍率锁定/恢复和前冲中取消；根轨迹按实际CMC转换时朝向独立积分，保留5cm误差门槛。真实自主PounceImpact另通过 **15项、0失败**：两次远距起招接触前实际前进约508cm与359cm，普通格挡退后200.057cm；未防御扣30并完成击飞、落地、起身和实例清理。连续Tap另通过21项，12次覆盖六招、生命100，窗口测试接触间隔中位数1.05秒/P90为1.10秒。BossFSM通过15项，11次起招覆盖六招、9次自然结束、1次真实收招惩罚；完整游弋1.450秒、实际423.73cm、切向407.67cm、4段路径。导航13项、转向12项、LowGrab14项回归通过；独立Guard/Attack/Retreat/Orbit共41项、独立视觉38项通过。该历史轮次最终合计 **3817项、0失败**，仅对应移动修订前的成功报告。响应分别出现真实重招、收招后Pressure、后撤追近和自然长游弋；独立游弋实测1.700秒/487.50cm。详见 [完整记录与调参](Docs/Boris招式表现与动作响应.txt)。[飞扑](Docs/Screenshots/BorisPresentation_Pounce_Flight.png)、[击飞](Docs/Screenshots/BorisPresentation_Pounce_PlayerAirborne.png)、[重击收身](Docs/Screenshots/BorisPresentation_Heavy_FullRecovery.png)。

历史状态机重构（2026-11-14、本轮表现扩展之前）：当时五招连续玩法2950项、独立CaptureBossFSM17项，均通过；历史 [前摇](Docs/Screenshots/BorisBossFSM_Windup.png)、[命中](Docs/Screenshots/BorisBossFSM_Active.png)、[收招](Docs/Screenshots/BorisBossFSM_Recovery.png) 为同一动作序号。F1与引擎wireframe绑定冲突已修复。这些记录不代替当前六招与长游弋验收。

更早历史基线：LowGrab/Leap轮次玩法2729项、根运动/游弋轮次2193项、全身抖动与招式扩展轮次1663项，独立截图分别24/20/21项。旧固定burst、按招预约导航及强制第二招Leap已退役；历史结果、截图和GPU异常日志保留在框架文档。本项目仍为单机Demo，固定步长不代表硬件性能；Shipping 打包与启动检查见下文，尚未执行联网发行验收，音频检查不代替人工混音审听。

## 操作

| 输入 | 行为 |
| --- | --- |
| WASD / 鼠标 | 移动 / 转镜 |
| 左 Shift / 左 Ctrl / Space | 翻滚 / 切换持续奔跑与行走 / 跳跃 |
| 左键 / F | 普攻连段 / 根运动突进技能 |
| 新按下右键 / 持续按住 | 进入有效格挡后的短窗弹反 / 普通格挡，可持刀四向移动 |
| 按住右键时按左键 | 精防动作；命中窗口内成功防御自动派生挑空下劈 |
| 左 Alt | 翻滚备用键 |
| 中键 / Q、E / R | 锁定 / 切换目标 / 镜头回正 |
| T | 开关训练目标的攻击练习 |
| F1 | 状态调试显示 |

## 当前实现

- `Source/bigbighdemo/Samurai`：角色、移动、原生动画图、Enhanced Input 和相机。
- `Samurai/Combat`：GAS 动作、前摇/打击/后摇时序、打断规则、输入缓存、蒙太奇通知、武器扫掠与伤害。
- 精防派生挑空下劈使用独立 Counter 动作，和 F 突进技能分开；前摇和打击段受输入保护，后摇可被移动取消。
- 敌人击飞与下砸驱动真实碰撞体。下劈实际造成伤害后触发局部短顿帧、轻震和镜头推近；空挥和免伤不触发，多目标不叠加反馈。
- 下劈实际扣血后出现刀刃外侧 30% 的冷白拖尾、触点小火花/闪点，并触发金属命中音效；目标真实扫到地面后，再触发脚边尘屑、砸地音效和约 36cm 高、退开 55cm、持续 0.30 秒的反弹。恢复移动不会取消已经确认的落地结果。音效为项目原创合成资产，已在有效音频设备的 PIE 中确认两个音频组件实际播放，尚未进行人工听审与混音验收。
- 精防接触停顿从 0.22 秒缩至 0.085 秒；派生镜头改为单一权重淡入，消除长停顿之后再次缓慢入镜的等待。下劈水平镜距由 375cm 调至 440cm，命中请求推近由 70cm 调至 55cm，上挑低机位和慢上挑、快下降的动作节奏保留。
- 自由相机 FOV 为 94°，锁定 FOV 独立为 86°；挑空采用偏右低机位、广角与平滑 Dutch 倾斜，强调前景透视。真实挑飞后玩家与目标同步慢上挑、快下降，接触前恢复基准倍率；下劈镜头提前到位，保留角色在画面中的下坠位移。追击特写独占鼠标/摇杆、回正和切换锁定输入，进入后摇后平滑恢复视角与控制；所有位移仍经过最终碰撞检测。

当前为单机 Demo。原地图保留训练靶，独立敌人练习场使用 Paragon Boris；已完成 Win64 Shipping 打包和独立游戏启动检查，尚未完成多人联网验收。`Docs` 中早期 3C 文档保留开发阶段记录，最新镜头参数见 `Docs/镜头构图与项目初始化.txt`。

## 命中反馈调参

| 位置 | 参数 |
| --- | --- |
| `/Game/SamuraiCombat/DA_SamuraiCombatConfig` 的 Defense | `PrecisionHoldSeconds = 0.085`，精防接触停顿 |
| 玩家 `SamuraiCamera` 组件 | `AerialCounterDistance = 440`、`SlamPushInDistance = 55`，下劈镜距和命中请求推近 |
| 玩家 `CombatFeedback` 组件 | `TrailLifetime = 0.22`、`ImpactVolume = 0.8`、`GroundVolume = 0.6`；可替换两组材质和两段音效资产 |
| 受击目标 `SamuraiAirborneReactionComponent` | `GroundReboundHeight = 36`、`GroundReboundDistance = 55`、`GroundReboundSeconds = 0.30` |

反馈资产位于 `/Game/SamuraiCombat/Feedback`。刀光、火花和音效由有效命中确认，不由动画播放或按键直接触发；刀光在命中前只缓存刀身位置。镜头推近还受画面余量、角色净空和碰撞限制，实际距离可小于请求值。

## 验证

先保存并关闭占用项目 DLL 的编辑器。脚本的 `-EngineRoot` 参数填写本机 UE 安装目录：

```powershell
& '.\Scripts\SamuraiCombat\RunGuardValidation.ps1' -EngineRoot $EngineRoot
& '.\Scripts\SamuraiCombat\RunGuardPIEValidation.ps1' -EngineRoot $EngineRoot
& '.\Scripts\Samurai3C\RunValidation.ps1' -Suite Camera -EngineRoot $EngineRoot
```

独立视觉截图可使用 `RunGuardPIEValidation.ps1 -Capture Ground`、`Lift`、`Apex`、`Descent`、`Contact`、`Slam` 或 `GroundImpact`；其中 `Contact` 捕捉刀身接触，`GroundImpact` 捕捉目标砸地。报告与截图写入 `Saved/CodexCombat`，不提交生成输出。固定步长测试验证行为一致性，不代表硬件性能。

此前镜头与命中反馈轮次的 Development Editor 构建通过；30/60/120Hz Guard 各 111 项、原地图有声真实输入 PIE 82 项、Camera 6 项、Airborne 20 项，共 **441 项检查通过、0 失败**。精防到派生实测 0.100 秒，顶点到下劈实际扣血 0.283 秒，最大相机角速 245.85°/s、命中推进 55cm。该轮最终表现位置修正后再次构建通过，60Hz Guard 111 项及有声 Contact 30 项复测通过。

独立 Contact、GroundImpact 各 30 项检查及视觉复核通过：[命中反馈](Docs/Screenshots/CounterContactFeedback.png)、[落地反馈](Docs/Screenshots/CounterGroundFeedback.png)。命中后约 50ms 可见冷白窄尾迹和暖色局部闪点/火花，角色与刀身清晰；脚边尘屑保持小尺寸，特效保留深度测试。金属命中与砸地音频均验证了有效设备上的 `is_playing` 状态，尚未进行人工听审与混音验收。

## Windows 打包

2026-12-01 使用 UE 5.8.4 完成 Win64 Shipping 构建、Cook、Stage 和 Archive（UAT ExitCode=0）。本次归档为 `Saved/Packages/Boris-Win64-Shipping-20261201-185725/Windows`，28 个文件、899,233,265 字节（约 858 MiB）。IoStore 清单包含 2,809 项，练习场、能量配置与材质、第四段动画、战斗音效和死亡动画等 19 项关键资产均已核对。独立游戏已启动进入练习场，角色、血条及战斗特效正常显示，并交由用户试玩；本次启动检查不替代此前专项机制测试，也未重新完成整套结算/再战回归。Cook 为 0 错误、1 警告：旧 Paragon `Orion_Proto_Retarget` 的 Rig 类缺失。

运行 `Scripts/PackageWin64.ps1 -EngineRoot 'D:\YourPath\UE_5.8'` 生成 Win64 Shipping 版本，默认地图为 Boris 练习场。需要调试包时加 `-Configuration Development`。脚本保留每次独立归档，输出到 `Saved/Packages/Boris-Win64-配置-时间/Windows`；也可用 `-ArchiveDirectory` 指定一个尚不存在的目录。

分发时保留整个 `Windows` 文件夹，运行其中的 `bigbighdemo.exe`，不要单独拷贝可执行文件。首次运行所需组件安装器位于 `Engine/Extras/Redist/en-us`。打包采用 Pak/IoStore 压缩并禁用 Cook ZenStore，临时文件和派生数据缓存写入项目 `Saved`，不会改动全局缓存设置。日志与当前输出路径记录在 `Saved/CodexPackage`；发行目录、缓存和自动生成的文件顺序日志不进入 Git。

## 仓库内容

包含 `Source`、`Config`、`Content`、`Scripts`、`Docs`、工程描述及工具链配置。Unreal 的缓存、编译结果、编辑器本地状态和日志通过 `.gitignore` 排除；`.uasset` 与 `.umap` 由 LFS 管理。

GhostSamurai 等第三方资产沿用其原有授权，本仓库不对这些资产授予新的许可。
