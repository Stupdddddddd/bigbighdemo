# bigbighdemo

UE 5.8 第三人称 ARPG 战斗 Demo。当前包含角色 3C、GAS 分层动作、根运动技能、格挡与精确防御，以及挑空下劈派生和命中镜头反馈。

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

默认地图：`/Game/Samurai3C/Maps/L_SamuraiMovement`。打开后点击 Play。

## 操作

| 输入 | 行为 |
| --- | --- |
| WASD / 鼠标 | 移动 / 转镜 |
| Shift / Ctrl / Space | 冲刺 / 切换步行 / 跳跃 |
| 左键 / F | 普攻连段 / 根运动突进技能 |
| 按住右键 | 格挡，可持刀四向移动 |
| 按住右键时按左键 | 精防动作；命中窗口内成功防御自动派生挑空下劈 |
| Alt | 闪避 |
| 中键 / Q、E / R | 锁定 / 切换目标 / 镜头回正 |
| T | 开关训练目标的攻击练习 |
| F1 | 状态调试显示 |

## 当前实现

- `Source/bigbighdemo/Samurai`：角色、移动、原生动画图、Enhanced Input 和相机。
- `Samurai/Combat`：GAS 动作、前摇/打击/后摇时序、打断规则、输入缓存、蒙太奇通知、武器扫掠与伤害。
- 精防派生挑空下劈使用独立 Counter 动作，和 F 突进技能分开；前摇和打击段受输入保护，后摇可被移动取消。
- 敌人击飞与下砸驱动真实碰撞体。下劈实际造成伤害后触发局部短顿帧、轻震和镜头推近；空挥和免伤不触发，多目标不叠加反馈。
- 自由相机 FOV 为 94°，锁定 FOV 独立为 86°；挑空采用偏右的低机位与 88°视角，强调玩家在左、敌人在右的透视关系。下劈机位与命中特写保留平滑恢复、手动让权及最终碰撞检测。

当前为单机 Demo。敌人为训练占位模型；尚未完成发行打包或多人联网验收。`Docs` 中早期 3C 文档保留开发阶段记录，最新镜头参数见 `Docs/镜头构图与项目初始化.txt`。

## 验证

先保存并关闭占用项目 DLL 的编辑器。脚本的 `-EngineRoot` 参数填写本机 UE 安装目录：

```powershell
& '.\Scripts\SamuraiCombat\RunGuardValidation.ps1' -EngineRoot $EngineRoot
& '.\Scripts\SamuraiCombat\RunGuardPIEValidation.ps1' -EngineRoot $EngineRoot
& '.\Scripts\Samurai3C\RunValidation.ps1' -Suite Camera -EngineRoot $EngineRoot
```

独立视觉截图可使用 `RunGuardPIEValidation.ps1 -Capture Lift`、`Apex` 或 `Slam`。报告与截图写入 `Saved/CodexCombat`，不提交生成输出。固定步长测试验证行为一致性，不代表硬件性能。

## 仓库内容

包含 `Source`、`Config`、`Content`、`Scripts`、`Docs`、工程描述及工具链配置。Unreal 的缓存、编译结果、编辑器本地状态和日志通过 `.gitignore` 排除；`.uasset` 与 `.umap` 由 LFS 管理。

GhostSamurai 等第三方资产沿用其原有授权，本仓库不对这些资产授予新的许可。
