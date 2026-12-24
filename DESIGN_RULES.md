# HypnoEndfield 核心設計準則

## 最高原則
**EAI 至始至終只是底層工具；所有玩法、流程、操作、UI 與互動邏輯，一律遵照 HypnoWorker 1.4。**

## 具體約束
1. **玩法優先於 EAI 舊邏輯**：
   - EAI 僅提供底層能力（骨骼讀寫、角色召喚、動畫播放、D3D11 渲染、相機 hook、表情／液體／脫衣驅動）。
   - 不得讓 EAI 的「預設隊員（如佩利卡）／手動配對接口／編輯器式選單／舊狀態機」滲透到 HypnoEndfield 的玩家體驗。
2. **單一目標權威（Hypnotized Target Authority）**：
   - 所有互動（催眠深度／抵抗／模式、表情、耳語、觸摸、服從、跟我來、脫衣／素體替換、響指喚醒、第一人稱／環繞夥伴、H 互動）**一律作用於玩家真正用手機瞄準並催眠的目標**（`hypnoLockedKey` / `hypnoLockedGo`）。
   - **禁止**在鎖定 NPC 或其他角色時靜默退回隊伍裡的佩利卡；若目標尚未支援某項功能（例如 CPU 蒙皮路人 NPC 的 53 骨 H 動畫），必須明確提示並拒絕，絕不誤抓錯人。
3. **手機瞄準與範圍規則（比照 HypnoWorker）**：
   - 舉起催眠手機時必須以鏡頭準星實際對準目標且在有效距離內才能發動催眠。
   - 僅掃描**女性隊員**與**嚴格白名單的女性 NPC**（`npc_*` 含女性標記，排除 `Mesh_all`、配件、特效、環境物件與男性 NPC）。
4. **鏡頭與 UI（比照 HypnoWorker）**：
   - **純原生 Win32/GDI+ 空間 HUD（零 HTML、零系統白底 `TrackPopupMenuEx`）**。
   - 第一人稱（`F6`）直接從罪袋眼睛（`Bip001_Head`）正前方看出去，左／右拖微調、滾輪調 FOV、雙擊中鍵歸零；環繞視角比照 HypnoWorker（左拖旋轉、中拖平移、滾輪縮放、雙擊中鍵重置）。
   - 切換體位／階段必須**原地無縫淡入淡出**，不得退出重進或閃回站立姿勢。
5. **資產與唯讀邊界**：
   - 商業解包資產（如 `.hwb`）僅留於 `artifact\HypnoEndfield\npc_body\`，嚴禁提交至 Git。
   - 禁止修改 `git-release\`、原始 EAI 模組目錄、`%LOCALAPPDATA%\AnimationImporter\Endfield\` 與 `HypnoWorker1.4\` 原始檔。
