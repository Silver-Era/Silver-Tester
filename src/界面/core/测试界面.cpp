//测试操作界面 —— 实现（声明见 测试界面.h）
#include "测试界面.h"

//获取测试运行器（读快照 / 下发请求）
#include "测试运行器.h"
//获取测试层级状态（按测试包判断可用性）
#include "测试层级状态.h"
//获取源码追踪状态（git 变更 → 套件可能失效）
#include "源码追踪.h"
//获取用例源码索引（用例自身文件 / 行号 / 行数）
#include "用例源码索引.h"
//获取运行记录（历史轮次浏览）
#include "运行记录.h"
//获取测试器设置（记录目录偏好）
#include "测试器设置.h"
//命令 UTF-8 路径显示
#include "编码.h"

//Dear ImGui
#include "imgui.h"

#include <algorithm>
#include <cstddef>
#include <cstdio>
#include <string>
#include <unordered_map>
#include <vector>


//银测命名空间
namespace 银测
{
    //文件内部工具
    namespace
    {
        //失败用例重跑清单上限（避免超长清单）
        constexpr std::size_t 失败清单上限 = 200;

        //—— 主题色 ——
        const ImVec4 主色(0.31f, 0.82f, 1.00f, 1.00f);
        const ImVec4 副色(0.45f, 0.55f, 1.00f, 1.00f);
        const ImVec4 成功色(0.34f, 0.89f, 0.54f, 1.00f);
        const ImVec4 失败色(1.00f, 0.36f, 0.48f, 1.00f);
        const ImVec4 跳过色(1.00f, 0.82f, 0.40f, 1.00f);
        const ImVec4 正文色(0.90f, 0.95f, 1.00f, 1.00f);
        const ImVec4 次要色(0.62f, 0.74f, 0.90f, 1.00f);

        //状态对应颜色
        ImVec4 状态色(Case_Status 状态)
        {
            if (状态 == Case_Status::Passed)
                return 成功色;
            if (状态 == Case_Status::Failed)
                return 失败色;
            return 跳过色;
        }

        //状态对应文字
        const char* 状态文字(Case_Status 状态)
        {
            if (状态 == Case_Status::Passed)
                return "通过";
            if (状态 == Case_Status::Failed)
                return "失败";
            return "跳过";
        }

        //按像素大小临时切换字号（字体系统支持动态字号）
        void 字号压入(float 字号)
        {
            ImGui::PushFont(ImGui::GetIO().Fonts->Fonts[0], 字号);
        }

        //卡片样式压入（半透明深蓝底 + 圆角 + 细边框）
        void 卡片样式压入(void)
        {
            ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.055f, 0.095f, 0.17f, 0.66f));
            ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.35f, 0.62f, 0.90f, 0.38f));
            ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 12.0f);
            ImGui::PushStyleVar(ImGuiStyleVar_ChildBorderSize, 1.0f);
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(14.0f, 12.0f));
        }

        //卡片样式弹出
        void 卡片样式弹出(void)
        {
            ImGui::PopStyleVar(3);
            ImGui::PopStyleColor(2);
        }

        //卡片标题（左侧亮条 + 标题 + 可选副标题）
        void 卡片标题(const char* 标题, const char* 副标题 = nullptr)
        {
            const ImVec2 起点 = ImGui::GetCursorScreenPos();
            //标题左侧的竖直亮条
            ImGui::GetWindowDrawList()->AddRectFilled(起点, ImVec2(起点.x + 3.0f, 起点.y + 18.0f),
                ImGui::GetColorU32(主色), 2.0f);
            ImGui::Dummy(ImVec2(9.0f, 1.0f));
            ImGui::SameLine(0.0f, 0.0f);
            字号压入(19.0f);
            ImGui::TextColored(正文色, "%s", 标题);
            ImGui::PopFont();
            if (副标题 != nullptr)
            {
                ImGui::SameLine(0.0f, 8.0f);
                ImGui::TextColored(次要色, "%s", 副标题);
            }
            ImGui::Spacing();
        }

        //渐变进度条（自绘：底槽 + 双色填充 + 居中文本）
        void 渐变进度条(float 进度, const std::string& 文本)
        {
            const ImVec2 尺寸(ImGui::GetContentRegionAvail().x, 18.0f);
            const ImVec2 起点 = ImGui::GetCursorScreenPos();
            //占位并响应交互（仅为占据布局空间）
            ImGui::InvisibleButton("##渐变进度", 尺寸);
            ImDrawList* 列表 = ImGui::GetWindowDrawList();
            const ImVec2 终点(起点.x + 尺寸.x, 起点.y + 尺寸.y);

            //进度底槽
            列表->AddRectFilled(起点, 终点, ImGui::GetColorU32(ImVec4(1.0f, 1.0f, 1.0f, 0.09f)), 9.0f);
            //进度填充（左深右亮的两段渐变）
            const float 比例 = std::clamp(进度, 0.0f, 1.0f);
            const float 填充宽 = 尺寸.x * 比例;
            if (填充宽 > 2.0f)
            {
                const ImVec2 填充终点(起点.x + 填充宽, 终点.y);
                列表->AddRectFilledMultiColor(起点, 填充终点,
                    ImGui::GetColorU32(副色), ImGui::GetColorU32(主色),
                    ImGui::GetColorU32(主色), ImGui::GetColorU32(副色));
            }
            //居中文本
            const ImVec2 文本尺寸 = ImGui::CalcTextSize(文本.c_str());
            列表->AddText(ImVec2(起点.x + (尺寸.x - 文本尺寸.x) * 0.5f, 起点.y + (尺寸.y - 文本尺寸.y) * 0.5f),
                ImGui::GetColorU32(ImVec4(0.97f, 0.99f, 1.0f, 1.0f)), 文本.c_str());
        }

        //状态胶囊（圆角底 + 描边 + 居中文字）
        void 状态胶囊(const char* 文本, const ImVec4& 色)
        {
            const ImVec2 文本尺寸 = ImGui::CalcTextSize(文本);
            const ImVec2 起点 = ImGui::GetCursorScreenPos();
            const ImVec2 尺寸(文本尺寸.x + 18.0f, 文本尺寸.y + 5.0f);
            ImGui::Dummy(尺寸);
            ImDrawList* 列表 = ImGui::GetWindowDrawList();
            const ImVec2 终点(起点.x + 尺寸.x, 起点.y + 尺寸.y);
            ImVec4 底色 = 色;
            底色.w = 0.18f;
            列表->AddRectFilled(起点, 终点, ImGui::GetColorU32(底色), 9.0f);
            列表->AddRect(起点, 终点, ImGui::GetColorU32(ImVec4(色.x, 色.y, 色.z, 0.55f)), 9.0f, 0, 1.0f);
            列表->AddText(ImVec2(起点.x + 9.0f, 起点.y + 2.0f), ImGui::GetColorU32(色), 文本);
        }

        //统计小块（数值 + 说明）
        void 统计小块(const char* 说明, const std::string& 数值, const ImVec4& 色)
        {
            ImGui::BeginGroup();
            字号压入(21.0f);
            ImGui::TextColored(色, "%s", 数值.c_str());
            ImGui::PopFont();
            ImGui::TextColored(次要色, "%s", 说明);
            ImGui::EndGroup();
        }

        //套件聚合统计（用于选择树的彩色状态点）
        struct 套件统计
        {
            uint64_t 通过 = 0;
            uint64_t 失败 = 0;
            uint64_t 跳过 = 0;
        };

        //关键词匹配（空关键词视为命中）
        bool 含关键词(const std::string& 文本, const std::string& 关键词)
        {
            if (关键词.empty())
                return true;
            return 文本.find(关键词) != std::string::npos;
        }

        //从当前轮失败用例构造「重跑失败」的用例清单（套件.用例…）
        std::vector<std::string> 失败用例清单生成(const std::vector<Case_Result>& 用例表)
        {
            std::vector<std::string> 清单;
            for (const Case_Result& 用例 : 用例表)
            {
                if (用例.status != Case_Status::Failed)
                    continue;
                清单.push_back(用例.suite + "." + 用例.name);
                if (清单.size() >= 失败清单上限)
                    break;
            }
            return 清单;
        }

        //绘制柔光晕（多层同心圆近似径向渐变）
        void 绘制光晕(ImDrawList* 列表, const ImVec2& 圆心, float 半径, const ImVec4& 色)
        {
            const int 层数 = 26;
            for (int 层 = 层数; 层 >= 1; --层)
            {
                const float 比例 = static_cast<float>(层) / static_cast<float>(层数);
                ImVec4 层色 = 色;
                层色.w = 0.006f + 0.028f * (1.0f - 比例);
                列表->AddCircleFilled(圆心, 半径 * 比例, ImGui::GetColorU32(层色), 64);
            }
        }

        //单个套件行绘制（按层级分组时复用）：状态点 + 套件复选框 + 展开树 + 右键菜单
        void 套件行绘制(Test_Selection_Model& 模型, std::size_t 套件序号, const std::string& 关键词,
            std::unordered_map<std::string, 套件统计>& 套件结果, std::string& 运行提示)
        {
            const std::vector<Suite_Entry>& 套件表 = 模型.suite_table_get();
            const Suite_Entry& 套件 = 套件表[套件序号];

            ImGui::PushID(static_cast<int>(套件序号));
            //套件状态点：有失败显示红色，有通过显示绿色，未运行显示灰色（未运行的套件按默认值插入）
            const 套件统计& 套件聚合 = 套件结果[套件.name];
            const ImVec4 点色 = 套件聚合.失败 > 0 ? 失败色
                : (套件聚合.通过 > 0 ? 成功色 : 次要色);
            const ImVec2 点起点 = ImGui::GetCursorScreenPos();
            const float 行高 = ImGui::GetTextLineHeight();
            ImGui::Dummy(ImVec2(11.0f, 行高));
            ImGui::GetWindowDrawList()->AddCircleFilled(
                ImVec2(点起点.x + 4.5f, 点起点.y + 行高 * 0.5f), 3.5f,
                ImGui::GetColorU32(点色), 16);
            ImGui::SameLine(0.0f, 4.0f);
            //套件级复选框
            bool 套件勾选 = 模型.suite_all_checked(套件序号);
            if (ImGui::Checkbox("##套件勾选", &套件勾选))
                模型.suite_check_set(套件序号, 套件勾选);
            ImGui::SameLine(0.0f, 6.0f);

            //已选计数标签
            std::size_t 套件已选 = 0;
            for (const Case_Entry& 用例 : 套件.case_list)
            {
                if (用例.checked)
                    ++套件已选;
            }
            std::string 节点标签 = 套件.name + "（" + std::to_string(套件已选)
                + "/" + std::to_string(套件.case_list.size()) + "）";
            //源码追踪：关联源码变更的套件整行标黄
            std::vector<std::string> 变更文件;
            const bool 源码变更 = 源码追踪_套件状态查询(套件.package, 套件.name, &变更文件);
            if (源码变更)
                节点标签 += "  [源码变更]";
            //展开态由模型持有
            ImGui::SetNextItemOpen(模型.suite_expanded(套件序号), ImGuiCond_Always);
            if (源码变更)
                ImGui::PushStyleColor(ImGuiCol_Text, 跳过色);
            const bool 展开 = ImGui::TreeNodeEx("##节点",
                ImGuiTreeNodeFlags_OpenOnArrow | ImGuiTreeNodeFlags_SpanAvailWidth,
                "%s", 节点标签.c_str());
            if (源码变更)
                ImGui::PopStyleColor();
            //悬停展示变更文件
            if (源码变更 && ImGui::IsItemHovered())
            {
                ImGui::BeginTooltip();
                ImGui::TextUnformatted("关联源码已变更，用例可能失效：");
                for (std::size_t 序号 = 0; 序号 < 变更文件.size() && 序号 < 8; ++序号)
                    ImGui::BulletText("%s", 变更文件[序号].c_str());
                ImGui::EndTooltip();
            }
            //右键菜单：默认全部勾选时「点复选框」是取消，故提供显式的只选 / 全选 / 清空
            if (ImGui::BeginPopupContextItem("##套件菜单"))
            {
                if (ImGui::MenuItem("只选此项"))
                {
                    模型.all_clear();
                    模型.suite_check_set(套件序号, true);
                    运行提示.clear();
                }
                if (ImGui::MenuItem("全选此项"))
                {
                    模型.suite_check_set(套件序号, true);
                    运行提示.clear();
                }
                if (ImGui::MenuItem("清空此项"))
                    模型.suite_check_set(套件序号, false);
                ImGui::EndPopup();
            }
            if (展开 != 模型.suite_expanded(套件序号))
                模型.suite_expand_set(套件序号, 展开);
            if (展开)
            {
                for (std::size_t 用例序号 = 0; 用例序号 < 套件.case_list.size(); ++用例序号)
                {
                    const Case_Entry& 用例 = 套件.case_list[用例序号];
                    if (!含关键词(套件.name, 关键词) && !含关键词(用例.name, 关键词))
                        continue;
                    ImGui::PushID(static_cast<int>(用例序号));
                    bool 用例勾选 = 用例.checked;
                    if (ImGui::Checkbox(用例.name.c_str(), &用例勾选))
                        模型.case_check_set(套件序号, 用例序号, 用例勾选);
                    ImGui::PopID();
                }
                ImGui::TreePop();
            }
            ImGui::PopID();
        }

        //层级分组绘制：标题行（层级复选框 + 包折叠 + 只选此层 + 状态）+ 该层全部套件
        void 层级分组绘制(Test_Selection_Model& 模型, std::size_t 层级, const std::string& 关键词,
            std::unordered_map<std::string, 套件统计>& 套件结果,
            const Layer_Version_State* 状态, bool 隔离, std::string& 运行提示)
        {
            //空层级不显示（未识别层级的兜底分组同理）
            if (模型.layer_case_count(层级) == 0)
                return;

            //包折叠状态（跨帧保持；缺省展开）
            static std::unordered_map<std::size_t, bool> 层展开;
            const auto 展开项 = 层展开.find(层级);
            bool 本层展开 = 展开项 == 层展开.end() ? true : 展开项->second;

            ImGui::PushID(static_cast<int>(1000 + 层级));
            bool 层勾选 = 模型.layer_all_checked(层级);
            //三态观感：半选时用黄色文字提示，复选框本身仍为二态
            if (ImGui::Checkbox("##层勾选", &层勾选))
                模型.layer_check_set(层级, 层勾选);
            ImGui::SameLine(0.0f, 6.0f);
            const ImVec4 层色 = 隔离 ? 失败色
                : (模型.layer_half_checked(层级) ? 跳过色 : 正文色);
            字号压入(17.0f);
            ImGui::TextColored(层色, "%s（%zu/%zu）",
                test_layer_name(static_cast<Test_Layer>(层级)),
                模型.layer_checked_count(层级), 模型.layer_case_count(层级));
            ImGui::PopFont();
            ImGui::SameLine(0.0f, 8.0f);
            //包折叠按钮：只收起/展开该层，不影响勾选
            if (ImGui::ArrowButton("##层折叠", 本层展开 ? ImGuiDir_Down : ImGuiDir_Right))
            {
                本层展开 = !本层展开;
                层展开[层级] = 本层展开;
            }
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip(本层展开 ? "折叠该包" : "展开该包");
            ImGui::SameLine(0.0f, 10.0f);
            if (ImGui::SmallButton("只选此层"))
            {
                模型.layer_check_only(层级);
                运行提示.clear();
            }
            //无基线徽标：明确指出是哪个包没建立基线
            const char* 包标识 = test_layer_package_id(static_cast<Test_Layer>(层级));
            if (包标识 != nullptr && 包标识[0] != '\0' && 源码追踪_包基线缺失(包标识))
            {
                ImGui::SameLine(0.0f, 8.0f);
                状态胶囊("无基线", 次要色);
                if (ImGui::IsItemHovered())
                    ImGui::SetTooltip("该包尚未建立源码追踪基线，成功运行一轮后自动建立");
            }
            //不可用徽标与原因（仅隔离区显示）
            if (隔离 && 状态 != nullptr)
            {
                ImGui::SameLine(0.0f, 8.0f);
                状态胶囊("不可用", 失败色);
                for (const std::string& 原因 : 状态->reasons)
                    ImGui::TextColored(次要色, "    %s", 原因.c_str());
            }

            //折叠时只保留标题行
            if (!本层展开)
            {
                ImGui::PopID();
                ImGui::Spacing();
                return;
            }

            //该层全部套件
            const std::vector<Suite_Entry>& 套件表 = 模型.suite_table_get();
            for (std::size_t 套件序号 = 0; 套件序号 < 套件表.size(); ++套件序号)
            {
                const Suite_Entry& 套件 = 套件表[套件序号];
                //仅绘制属于本层的套件
                if (static_cast<std::size_t>(套件.layer) != 层级)
                    continue;
                //套件与用例都未命中关键词时隐藏
                bool 命中 = 含关键词(套件.name, 关键词);
                if (!命中)
                {
                    for (const Case_Entry& 用例 : 套件.case_list)
                    {
                        if (含关键词(用例.name, 关键词))
                        {
                            命中 = true;
                            break;
                        }
                    }
                }
                if (!命中)
                    continue;
                套件行绘制(模型, 套件序号, 关键词, 套件结果, 运行提示);
            }
            ImGui::PopID();
            ImGui::Spacing();
        }

        //绘制四角渐变背景 + 两个随时间缓慢漂移的光晕
        void 绘制渐变背景(void)
        {
            const ImGuiViewport* 视口 = ImGui::GetMainViewport();
            const ImVec2 左上 = 视口->Pos;
            const ImVec2 右下(左上.x + 视口->Size.x, 左上.y + 视口->Size.y);
            ImDrawList* 列表 = ImGui::GetBackgroundDrawList();

            //四角渐变：深海蓝 → 靛蓝 → 青绿
            列表->AddRectFilledMultiColor(左上, 右下,
                ImGui::GetColorU32(ImVec4(0.035f, 0.050f, 0.105f, 1.0f)),
                ImGui::GetColorU32(ImVec4(0.075f, 0.095f, 0.225f, 1.0f)),
                ImGui::GetColorU32(ImVec4(0.050f, 0.065f, 0.150f, 1.0f)),
                ImGui::GetColorU32(ImVec4(0.030f, 0.125f, 0.170f, 1.0f)));

            //缓慢漂移的青蓝与紫蓝光晕（增加层次，不喧宾夺主）
            const float 时间 = static_cast<float>(ImGui::GetTime());
            const ImVec2 光心一(
                左上.x + 视口->Size.x * (0.20f + 0.07f * std::sin(时间 * 0.21f)),
                左上.y + 视口->Size.y * (0.14f + 0.06f * std::cos(时间 * 0.17f)));
            const ImVec2 光心二(
                左上.x + 视口->Size.x * (0.82f + 0.05f * std::cos(时间 * 0.19f)),
                左上.y + 视口->Size.y * (0.78f + 0.06f * std::sin(时间 * 0.15f)));
            绘制光晕(列表, 光心一, 视口->Size.x * 0.42f, ImVec4(0.20f, 0.62f, 1.00f, 1.0f));
            绘制光晕(列表, 光心二, 视口->Size.x * 0.34f, ImVec4(0.48f, 0.35f, 1.00f, 1.0f));
        }

        //用例源码页的套件分组（同一测试包下同名套件归为一组）
        struct 源码分组
        {
            //包标识
            std::string 包标识;
            //套件名
            std::string 套件;
            //该套件下的条目序号（指向条目表）
            std::vector<std::size_t> 条目序号;
        };

        //用例源码页的包分组（同一测试包的套件归为一组）
        struct 源码包分组
        {
            //包标识
            std::string 包标识;
            //该包下的套件分组序号（指向分组表）
            std::vector<std::size_t> 分组序号;
        };

        //分组是否命中关键词（包 / 套件 / 任一用例）
        bool 源码分组命中(const std::vector<用例源码条目>& 条目表, const 源码分组& 分组,
            const std::string& 关键词)
        {
            //空关键词视为命中
            if (关键词.empty())
                return true;
            if (含关键词(分组.包标识, 关键词) || 含关键词(分组.套件, 关键词))
                return true;
            for (std::size_t 序号 : 分组.条目序号)
            {
                if (含关键词(条目表[序号].用例, 关键词))
                    return true;
            }
            return false;
        }

        //用例源码页：左侧用例清单，右侧用例函数体（带原始行号）
        void 用例源码页绘制(void)
        {
            //—— 页面持有状态（跨帧保持） ——
            //搜索缓冲
            static char 搜索缓冲[128] = "";
            //选中的条目序号（-1 表示未选中）
            static int 选中条目 = -1;
            //分组缓存所属快照（换快照时重建分组）
            static const void* 已分组快照 = nullptr;
            //分组缓存
            static std::vector<源码分组> 分组表;
            //包分组缓存
            static std::vector<源码包分组> 包分组表;
            //代码缓存所属用例与内容
            static std::string 已读条目;
            static std::vector<std::string> 代码行表;
            static bool 代码读取成功 = false;
            //长代码行是否自动换行
            static bool 自动换行 = false;

            //取条目表快照（未扫描完成时为空表）
            const 用例源码条目表 快照 = 用例源码索引_快照();
            static const std::vector<用例源码条目> 空条目表;
            const std::vector<用例源码条目>& 条目表 = 快照 ? *快照 : 空条目表;

            //快照变化时重建分组（条目表已按包 / 套件 / 用例排序）
            if (快照.get() != 已分组快照)
            {
                分组表.clear();
                包分组表.clear();
                已分组快照 = 快照.get();
                for (std::size_t 序号 = 0; 序号 < 条目表.size(); ++序号)
                {
                    const 用例源码条目& 条目 = 条目表[序号];
                    //新套件分组（包或套件变化时）
                    const bool 新套件 = 分组表.empty() || 分组表.back().包标识 != 条目.包标识 ||
                        分组表.back().套件 != 条目.套件;
                    if (新套件)
                    {
                        源码分组 分组;
                        分组.包标识 = 条目.包标识;
                        分组.套件 = 条目.套件;
                        分组表.push_back(std::move(分组));
                        //包变化时新起一个包分组
                        if (包分组表.empty() || 包分组表.back().包标识 != 条目.包标识)
                        {
                            源码包分组 包分组;
                            包分组.包标识 = 条目.包标识;
                            包分组表.push_back(std::move(包分组));
                        }
                        //套件序号只在新建分组时登记一次
                        包分组表.back().分组序号.push_back(分组表.size() - 1);
                    }
                    分组表.back().条目序号.push_back(序号);
                }
                //重扫后旧选中可能越界
                if (选中条目 >= static_cast<int>(条目表.size()))
                    选中条目 = -1;
                //强制重读代码
                已读条目.clear();
            }
            //首次进入或重扫后默认选中首条，避免右侧空白
            if (选中条目 < 0 && !条目表.empty())
                选中条目 = 0;

            //统计总行数与最长用例
            std::size_t 总行数 = 0;
            int 最长行数 = 0;
            for (const 用例源码条目& 条目 : 条目表)
            {
                总行数 += static_cast<std::size_t>((std::max)(条目.行数, 0));
                最长行数 = (std::max)(最长行数, 条目.行数);
            }

            //顶部：扫描状态 + 统计 + 刷新
            if (ImGui::Button("重新扫描"))
                用例源码索引_重新扫描_异步();
            ImGui::SameLine();
            if (用例源码索引_是否扫描中())
                ImGui::TextColored(主色, "后台扫描中…");
            else
                ImGui::TextColored(次要色, "用例 %zu 个 · 合计 %zu 行 · 最长 %d 行",
                    条目表.size(), 总行数, 最长行数);
            ImGui::Spacing();

            //主体两栏：左清单 / 右代码
            const float 栏间距 = 10.0f;
            const float 主体宽度 = ImGui::GetContentRegionAvail().x;
            float 左栏宽 = (std::clamp)(主体宽度 * 0.34f, 320.0f, 560.0f);
            float 右栏宽 = 主体宽度 - 左栏宽 - 栏间距;
            //窗口过窄时按比例压缩左栏，保证右侧代码区完整可见
            if (右栏宽 < 300.0f)
            {
                左栏宽 = 主体宽度 * 0.42f;
                右栏宽 = (std::max)(主体宽度 - 左栏宽 - 栏间距, 1.0f);
            }

            卡片样式压入();
            ImGui::BeginChild("##用例清单", ImVec2(左栏宽, 0.0f), ImGuiChildFlags_Borders);
            {
                卡片标题("用例清单", "只统计用例自身代码");
                ImGui::SetNextItemWidth(-1.0f);
                ImGui::InputTextWithHint("##用例搜索", "搜索测试包 / 套件 / 用例…",
                    搜索缓冲, sizeof(搜索缓冲));
                ImGui::TextColored(次要色, "选中条目后在右侧查看函数体");
                ImGui::Separator();

                ImGui::BeginChild("##用例树", ImVec2(0.0f, 0.0f), ImGuiChildFlags_None);
                {
                    const std::string 关键词 = 搜索缓冲;
                    for (const 源码包分组& 包分组 : 包分组表)
                    {
                        //包内没有任何命中套件则整包跳过
                        bool 包命中 = false;
                        for (std::size_t 组序号 : 包分组.分组序号)
                        {
                            if (源码分组命中(条目表, 分组表[组序号], 关键词))
                            {
                                包命中 = true;
                                break;
                            }
                        }
                        if (!包命中)
                            continue;

                        ImGui::PushID(包分组.包标识.c_str());
                        //包节点（默认展开）
                        const bool 包展开 = ImGui::TreeNodeEx("##包",
                            ImGuiTreeNodeFlags_SpanAvailWidth | ImGuiTreeNodeFlags_DefaultOpen,
                            "测试包 %s", 包分组.包标识.c_str());
                        if (包展开)
                        {
                            for (std::size_t 组序号 : 包分组.分组序号)
                            {
                                const 源码分组& 分组 = 分组表[组序号];
                                //整组未命中则跳过
                                if (!源码分组命中(条目表, 分组, 关键词))
                                    continue;
                                ImGui::PushID(分组.套件.c_str());
                                //套件节点（默认展开）
                                const bool 套件展开 = ImGui::TreeNodeEx("##套件",
                                    ImGuiTreeNodeFlags_SpanAvailWidth | ImGuiTreeNodeFlags_DefaultOpen,
                                    "%s（%zu）", 分组.套件.c_str(), 分组.条目序号.size());
                                if (套件展开)
                                {
                                    for (std::size_t 序号 : 分组.条目序号)
                                    {
                                        const 用例源码条目& 条目 = 条目表[序号];
                                        //用例与组名均未命中则隐藏
                                        if (!含关键词(分组.包标识, 关键词) &&
                                            !含关键词(分组.套件, 关键词) &&
                                            !含关键词(条目.用例, 关键词))
                                            continue;
                                        ImGui::PushID(static_cast<int>(序号));
                                        const std::string 标签 = 条目.用例 + "  (" +
                                            std::to_string(条目.行数) + " 行)";
                                        if (ImGui::Selectable(标签.c_str(),
                                            选中条目 == static_cast<int>(序号)))
                                            选中条目 = static_cast<int>(序号);
                                        ImGui::PopID();
                                    }
                                    ImGui::TreePop();
                                }
                                ImGui::PopID();
                            }
                            ImGui::TreePop();
                        }
                        ImGui::PopID();
                    }
                }
                ImGui::EndChild();
            }
            ImGui::EndChild();
            卡片样式弹出();

            ImGui::SameLine(0.0f, 栏间距);

            //右侧：选中用例的函数体
            卡片样式压入();
            ImGui::BeginChild("##用例代码", ImVec2(右栏宽, 0.0f), ImGuiChildFlags_Borders);
            {
                //未选中任何用例
                if (选中条目 < 0)
                {
                    卡片标题("用例源码");
                    ImGui::TextColored(次要色, "在左侧选择一个用例，查看它的函数体与行数");
                }
                else
                {
                    const 用例源码条目& 条目 = 条目表[static_cast<std::size_t>(选中条目)];
                    卡片标题(条目.用例.c_str(), 条目.套件.c_str());
                    ImGui::Checkbox("自动换行", &自动换行);
                    ImGui::SameLine();
                    ImGui::TextColored(次要色, "文件 %s · 第 %d–%d 行 · 共 %d 行 · 宏 %s",
                        条目.显示路径.c_str(), 条目.起始行, 条目.结束行,
                        条目.行数, 条目.宏名.c_str());
                    ImGui::Separator();

                    //换用例（或换文件）时重读代码
                    const std::string 条目键 = 条目.显示路径 + "|" + 条目.用例 +
                        "|" + std::to_string(条目.起始行);
                    if (已读条目 != 条目键)
                    {
                        已读条目 = 条目键;
                        代码读取成功 = 用例源码_文件读取(条目.文件路径, 代码行表);
                    }
                    //读取失败提示
                    if (!代码读取成功)
                        ImGui::TextColored(失败色, "源码文件读取失败：%s", 条目.显示路径.c_str());
                    else
                    {
                        //长行不换行时提供横向滚动
                        ImGui::BeginChild("##代码滚动", ImVec2(0.0f, 0.0f), ImGuiChildFlags_None,
                            自动换行 ? ImGuiWindowFlags_None : ImGuiWindowFlags_HorizontalScrollbar);
                        for (int 行号 = 条目.起始行; 行号 <= 条目.结束行; ++行号)
                        {
                            //文件行数不足（扫描后文件被改动）时跳过
                            if (行号 < 1 || 行号 > static_cast<int>(代码行表.size()))
                                continue;
                            if (自动换行)
                                ImGui::TextWrapped("%5d  %s", 行号,
                                    代码行表[static_cast<std::size_t>(行号 - 1)].c_str());
                            else
                            {
                                ImGui::TextColored(次要色, "%5d", 行号);
                                ImGui::SameLine(0.0f, 10.0f);
                                ImGui::TextUnformatted(
                                    代码行表[static_cast<std::size_t>(行号 - 1)].c_str());
                            }
                        }
                        ImGui::EndChild();
                    }
                }
            }
            ImGui::EndChild();
            卡片样式弹出();
        }

        //源码追踪页：各测试包关联实现源码的变更状态
        void 源码追踪页绘制(void)
        {
            //—— 页面持有状态（跨帧保持） ——
            //包状态缓存（避免每帧拷贝全部套件表）
            static std::vector<包追踪状态> 包状态表;
            //是否已取过状态
            static bool 已取状态 = false;
            //上一帧是否扫描中（用于识别扫描完成）
            static bool 上次扫描中 = false;

            const bool 扫描中 = 源码追踪_是否扫描中();
            //首次进入或扫描刚结束时取一次状态快照
            if (!已取状态 || (上次扫描中 && !扫描中))
            {
                包状态表 = 源码追踪_包状态快照();
                //包顺序按标识稳定排序，避免哈希容器顺序抖动
                std::sort(包状态表.begin(), 包状态表.end(),
                    [](const 包追踪状态& 左, const 包追踪状态& 右)
                    {
                        return 左.包标识 < 右.包标识;
                    });
                已取状态 = true;
            }
            上次扫描中 = 扫描中;

            //顶部：摘要 + 刷新
            if (ImGui::Button("重新扫描"))
            {
                源码追踪_重新扫描_异步();
                已取状态 = false;
            }
            ImGui::SameLine();
            //扫描中优先提示
            if (扫描中)
                ImGui::TextColored(主色, "后台扫描中…");
            else if (!源码追踪_已启用())
                ImGui::TextColored(次要色, "未启用源码追踪（测试包未配置源码根或测试源码目录）");
            else
                ImGui::TextColored(次要色, "失效套件 %zu · 失效包 %zu · 无基线包 %zu",
                    源码追踪_失效套件数(), 源码追踪_失效包数(), 源码追踪_基线缺失包数());
            ImGui::TextColored(次要色,
                "本页追踪各套件依赖的实现源码是否变更；用例自身代码行数见「用例源码」页");
            ImGui::Separator();

            //包列表
            ImGui::BeginChild("##追踪包列表", ImVec2(0.0f, 0.0f), ImGuiChildFlags_None);
            {
                if (包状态表.empty())
                    ImGui::TextColored(次要色, "尚无追踪结果");
                for (const 包追踪状态& 包状态 : 包状态表)
                {
                    //失效套件计数
                    std::size_t 失效套件 = 0;
                    for (const auto& 项 : 包状态.套件表)
                    {
                        if (项.second.可能失效)
                            ++失效套件;
                    }

                    //包标题：启用 / 基线 / 失效标记
                    std::string 标题 = 包状态.包标识;
                    if (!包状态.已启用)
                        标题 += "（未启用追踪）";
                    if (包状态.基线缺失)
                        标题 += "  [无基线]";
                    if (包状态.包级失效)
                        标题 += "  [包级源码变更]";
                    if (失效套件 > 0)
                        标题 += "  [" + std::to_string(失效套件) + " 个套件变更]";

                    ImGui::PushID(包状态.包标识.c_str());
                    if (ImGui::CollapsingHeader(标题.c_str()))
                    {
                        //追踪错误
                        for (const std::string& 错误 : 包状态.错误)
                            ImGui::TextColored(失败色, "  %s", 错误.c_str());
                        //包级兜底变更
                        if (包状态.包级失效)
                        {
                            ImGui::TextColored(跳过色, "  包级变更文件：");
                            for (const std::string& 文件 : 包状态.包级变更)
                                ImGui::BulletText("%s", 文件.c_str());
                        }
                        //失效套件与各自变更文件（套件名排序，避免哈希容器顺序抖动）
                        std::vector<std::string> 失效套件名;
                        for (const auto& 项 : 包状态.套件表)
                        {
                            if (项.second.可能失效)
                                失效套件名.push_back(项.first);
                        }
                        std::sort(失效套件名.begin(), 失效套件名.end());
                        bool 有失效 = !失效套件名.empty();
                        for (const std::string& 套件名 : 失效套件名)
                        {
                            ImGui::TextColored(跳过色, "  套件 %s", 套件名.c_str());
                            for (const std::string& 文件 : 包状态.套件表.at(套件名).变更文件)
                                ImGui::BulletText("%s", 文件.c_str());
                        }
                        //包级与套件均无变更
                        if (!有失效 && !包状态.包级失效 && 包状态.错误.empty())
                            ImGui::TextColored(成功色, "  关联源码无变更");
                    }
                    ImGui::PopID();
                }
            }
            ImGui::EndChild();
        }

        //运行历史页：浏览已落盘的历史运行记录
        void 运行历史页绘制(Test_Runner& runner)
        {
            //—— 页面持有状态（跨帧保持） ——
            //历史索引
            static std::vector<运行记录索引项> 索引表;
            //是否已扫描过索引
            static bool 已扫描 = false;
            //当前选中序号（-1 表示未选中）
            static int 选中 = -1;
            //已读取的记录路径（换选中时重读）
            static std::string 已读路径;
            //当前记录
            static 运行记录 当前记录;
            //当前记录是否读取成功
            static bool 记录有效 = false;
            //读取错误
            static std::string 读取错误;
            //上一帧是否运行中（用于运行结束后自动刷新）
            static bool 上次运行中 = false;

            //运行刚结束：自动刷新历史
            const bool 运行中 = runner.is_running();
            if (上次运行中 && !运行中)
            {
                已扫描 = false;
                记录有效 = false;
            }
            上次运行中 = 运行中;

            //首次进入或手动刷新时扫描索引
            if (!已扫描)
            {
                std::string 扫描错误;
                运行记录_历史扫描(索引表, 扫描错误);
                已扫描 = true;
                //索引变短后旧选中越界
                if (选中 >= static_cast<int>(索引表.size()))
                    选中 = -1;
            }

            //—— 记录目录设置（自动导出位置） ——
            static char 目录缓冲[512] = "";
            static bool 目录缓冲已初始化 = false;
            static std::string 目录保存提示;
            //首次进入时用当前生效目录填充输入框
            if (!目录缓冲已初始化)
            {
                目录缓冲已初始化 = true;
                const std::string 文本 = 编码_路径到utf8(运行记录_目录获取());
                std::snprintf(目录缓冲, sizeof(目录缓冲), "%s", 文本.c_str());
            }
            ImGui::TextColored(次要色, "记录目录");
            ImGui::SameLine();
            ImGui::SetNextItemWidth(-250.0f);
            ImGui::InputTextWithHint("##记录目录", "自动导出 JSON / JUnit / HTML 的位置",
                目录缓冲, sizeof(目录缓冲));
            ImGui::SameLine();
            //应用并持久化
            if (ImGui::Button("应用目录"))
            {
                测试器设置 新设置 = 设置_读取();
                新设置.记录目录 = 编码_utf8到路径(目录缓冲);
                目录保存提示.clear();
                if (设置_保存(新设置, 目录保存提示))
                {
                    运行记录_目录设置(新设置.记录目录.empty() ?
                        设置_默认记录目录() : 新设置.记录目录);
                    //切换目录后重新扫描历史
                    已扫描 = false;
                    记录有效 = false;
                    已读路径.clear();
                    选中 = -1;
                }
            }
            ImGui::SameLine();
            //恢复默认目录
            if (ImGui::Button("恢复默认"))
            {
                测试器设置 新设置 = 设置_读取();
                新设置.记录目录.clear();
                目录保存提示.clear();
                if (设置_保存(新设置, 目录保存提示))
                {
                    const std::filesystem::path 默认目录 = 设置_默认记录目录();
                    运行记录_目录设置(默认目录);
                    const std::string 文本 = 编码_路径到utf8(默认目录);
                    std::snprintf(目录缓冲, sizeof(目录缓冲), "%s", 文本.c_str());
                    已扫描 = false;
                    记录有效 = false;
                    已读路径.clear();
                    选中 = -1;
                }
            }
            //保存失败提示
            if (!目录保存提示.empty())
                ImGui::TextColored(失败色, "%s", 目录保存提示.c_str());

            //顶部：刷新 + 目录
            if (ImGui::Button("刷新历史"))
            {
                已扫描 = false;
                记录有效 = false;
            }
            ImGui::SameLine();
            ImGui::TextColored(次要色, "共 %zu 轮 · %s", 索引表.size(),
                编码_路径到utf8(运行记录_目录获取()).c_str());
            ImGui::Spacing();

            //无任何历史
            if (索引表.empty())
            {
                ImGui::TextColored(次要色, "暂无历史记录：运行一轮测试后会自动落盘");
                return;
            }
            //默认选中最新一条
            if (选中 < 0)
                选中 = 0;

            const float 栏间距 = 10.0f;
            const float 主体宽度 = ImGui::GetContentRegionAvail().x;
            float 左栏宽 = (std::clamp)(主体宽度 * 0.32f, 320.0f, 520.0f);
            float 右栏宽 = 主体宽度 - 左栏宽 - 栏间距;
            //窗口过窄时按比例压缩左栏，保证右侧详情完整可见
            if (右栏宽 < 300.0f)
            {
                左栏宽 = 主体宽度 * 0.40f;
                右栏宽 = (std::max)(主体宽度 - 左栏宽 - 栏间距, 1.0f);
            }

            //左栏：历史列表
            卡片样式压入();
            ImGui::BeginChild("##历史列表", ImVec2(左栏宽, 0.0f), ImGuiChildFlags_Borders);
            {
                卡片标题("运行历史", "按时间倒序");
                ImGui::BeginChild("##历史滚动", ImVec2(0.0f, 0.0f), ImGuiChildFlags_None);
                {
                    for (int 序号 = 0; 序号 < static_cast<int>(索引表.size()); ++序号)
                    {
                        const 运行记录索引项& 项 = 索引表[static_cast<std::size_t>(序号)];
                        std::string 标签 = 项.时间 + "  第" + std::to_string(项.轮号) +
                            "轮  " + std::to_string(项.通过) + "/" + std::to_string(项.总数);
                        if (项.失败 > 0)
                            标签 += "  失败 " + std::to_string(项.失败);
                        if (ImGui::Selectable(标签.c_str(), 选中 == 序号))
                            选中 = 序号;
                    }
                }
                ImGui::EndChild();
            }
            ImGui::EndChild();
            卡片样式弹出();

            ImGui::SameLine(0.0f, 栏间距);

            //右栏：选中记录的详情
            const 运行记录索引项& 选中项 = 索引表[static_cast<std::size_t>(选中)];
            const std::string 选中路径 = 编码_路径到utf8(选中项.路径);
            if (已读路径 != 选中路径)
            {
                已读路径 = 选中路径;
                记录有效 = 运行记录_读取(选中项.路径, 当前记录, 读取错误);
            }

            卡片样式压入();
            ImGui::BeginChild("##历史详情", ImVec2(右栏宽, 0.0f), ImGuiChildFlags_Borders);
            {
                //读取失败
                if (!记录有效)
                {
                    卡片标题("历史详情");
                    ImGui::TextColored(失败色, "读取失败：%s", 读取错误.c_str());
                }
                else
                {
                    卡片标题("历史详情", 当前记录.时间.c_str());
                    ImGui::PushStyleColor(ImGuiCol_Text, 次要色);
                    ImGui::TextWrapped("第 %llu 轮 · %s · 主机 %s · 总耗时 %.2f s",
                        static_cast<unsigned long long>(当前记录.轮号),
                        当前记录.环境.构建配置.c_str(),
                        当前记录.环境.主机名.c_str(),
                        static_cast<double>(当前记录.耗时毫秒) / 1000.0);
                    ImGui::PopStyleColor();
                    ImGui::Spacing();

                    //统计胶囊
                    const std::string 通过文本 = "通过 " + std::to_string(当前记录.汇总.passed);
                    const std::string 失败文本 = "失败 " + std::to_string(当前记录.汇总.failed);
                    const std::string 跳过文本 = "跳过 " + std::to_string(当前记录.汇总.skipped);
                    const std::string 不稳定文本 = "不稳定 " + std::to_string(当前记录.汇总.不稳定数);
                    状态胶囊(通过文本.c_str(), 成功色);
                    ImGui::SameLine(0.0f, 6.0f);
                    状态胶囊(失败文本.c_str(), 失败色);
                    ImGui::SameLine(0.0f, 6.0f);
                    状态胶囊(跳过文本.c_str(), 跳过色);
                    ImGui::SameLine(0.0f, 6.0f);
                    状态胶囊(不稳定文本.c_str(), 跳过色);
                    ImGui::Spacing();

                    //测试包版本
                    if (!当前记录.环境.包环境集.empty())
                    {
                        ImGui::TextColored(正文色, "测试包版本");
                        for (const 包环境& 包 : 当前记录.环境.包环境集)
                        {
                            const std::string 提交 = 包.提交哈希.empty() ? "-" : 包.提交哈希;
                            ImGui::TextColored(次要色, "  %s · %s",
                                包.标识.c_str(), 提交.c_str());
                        }
                    }

                    ImGui::Separator();
                    //慢用例排行（按耗时从高到低）
                    if (!当前记录.用例.empty())
                    {
                        std::vector<const Case_Result*> 按耗时;
                        按耗时.reserve(当前记录.用例.size());
                        for (const Case_Result& 用例 : 当前记录.用例)
                            按耗时.push_back(&用例);
                        const std::size_t 前列数 = (std::min)(按耗时.size(),
                            static_cast<std::size_t>(10));
                        std::partial_sort(按耗时.begin(), 按耗时.begin() + 前列数,
                            按耗时.end(),
                            [](const Case_Result* 左, const Case_Result* 右)
                            {
                                return 左->elapsed_ms > 右->elapsed_ms;
                            });
                        ImGui::TextColored(正文色, "慢用例 TOP 10");
                        for (std::size_t 序 = 0; 序 < 前列数; ++序)
                        {
                            const Case_Result& 用例 = *按耗时[序];
                            ImGui::TextColored(次要色, "  %6lld ms  %s.%s",
                                static_cast<long long>(用例.elapsed_ms),
                                用例.suite.c_str(), 用例.name.c_str());
                        }
                    }

                    ImGui::Separator();
                    //当前记录内的失败用例
                    ImGui::TextColored(正文色, "失败用例");
                    bool 有失败 = false;
                    for (const Case_Result& 用例 : 当前记录.用例)
                    {
                        if (用例.status != Case_Status::Failed)
                            continue;
                        有失败 = true;
                        ImGui::TextColored(失败色, "  %s.%s", 用例.suite.c_str(),
                            用例.name.c_str());
                        for (const std::string& 行 : 用例.failures)
                            ImGui::TextColored(次要色, "      %s", 行.c_str());
                    }
                    if (!有失败)
                        ImGui::TextColored(成功色, "  无失败");

                    //当前记录内的不稳定用例
                    bool 有不稳定 = false;
                    for (const Case_Result& 用例 : 当前记录.用例)
                    {
                        if (!用例.不稳定)
                            continue;
                        if (!有不稳定)
                        {
                            ImGui::Separator();
                            ImGui::TextColored(正文色, "不稳定用例（重试通过）");
                        }
                        有不稳定 = true;
                        ImGui::TextColored(跳过色, "  %s.%s", 用例.suite.c_str(),
                            用例.name.c_str());
                    }

                    //包级错误
                    if (!当前记录.包级错误.empty())
                    {
                        ImGui::Separator();
                        ImGui::TextColored(失败色, "包级错误");
                        for (const std::string& 错误 : 当前记录.包级错误)
                            ImGui::TextColored(失败色, "  %s", 错误.c_str());
                    }
                }
            }
            ImGui::EndChild();
            卡片样式弹出();
        }
    }

    //测试执行页（原单页主体：选择树 / 运行控制 / 结果 / 详情 / 输出镜像）
    void 测试执行页绘制(Test_Runner& runner, Test_Selection_Model& model,
        const Ui_Runtime_Stats* 运行状态)
    {
        //—— 界面持有状态（跨帧保持） ——
        //搜索结果缓冲
        static char 搜索缓冲[128] = "";
        //选中结果行（-1 表示无选中）
        static int 选中结果 = -1;
        //是否只看失败
        static bool 只看失败 = false;
        //输出面板自动滚动
        static bool 自动滚动 = true;
        //层级可用状态（首次进入界面时读取；「重新检测」按钮可刷新）
        static std::vector<Layer_Version_State> 层级状态;
        //层级状态是否已读取
        static bool 层级状态已读 = false;
        //是否已按不可用层级做过默认隔离（整层取消勾选）
        static bool 不可用已隔离 = false;

        //每帧取只读快照（不限量：结果与输出交给表格裁剪器渲染）
        std::vector<Case_Result> 用例表;
        runner.cases_snapshot(用例表);
        std::vector<Round_Summary> 轮次表;
        runner.rounds_snapshot(轮次表);
        std::vector<Output_Line> 输出表;
        runner.output_tail(输出表);
        uint64_t 已完成 = 0;
        uint64_t 总数 = 0;
        runner.progress_get(已完成, 总数);

        //层级可用状态：首次进入（或点「重新检测」后）读取；首次读到不可用层级时默认整层取消勾选
        if (!层级状态已读)
        {
            层级状态 = layer_version_states_get();
            层级状态已读 = true;
            if (!不可用已隔离)
            {
                for (const Layer_Version_State& 状态 : 层级状态)
                {
                    if (!状态.outdated)
                        continue;
                    model.layer_check_set(static_cast<std::size_t>(状态.layer), false);
                }
                不可用已隔离 = true;
            }
        }
        //不可用层级数（顶部提示与左栏隔离区共用）
        uint64_t 不可用层数 = 0;
        for (const Layer_Version_State& 状态 : 层级状态)
        {
            if (状态.outdated)
                ++不可用层数;
        }

        //统计当前快照中的状态计数（总计数来自运行器，避免受结果缓冲上限影响）
        uint64_t 通过数 = 0;
        uint64_t 失败数 = 0;
        uint64_t 跳过数 = 0;
        runner.counts_get(通过数, 失败数, 跳过数);
        //按套件聚合结果（用于选择树的实时状态点）
        std::unordered_map<std::string, 套件统计> 套件结果;
        for (const Case_Result& 用例 : 用例表)
        {
            套件统计& 统计 = 套件结果[用例.suite];
            if (用例.status == Case_Status::Passed)
                ++统计.通过;
            else if (用例.status == Case_Status::Failed)
                ++统计.失败;
            else
                ++统计.跳过;
        }

        //—— 顶部：状态 + 进度 ——
        if (ImGui::BeginTable("##顶栏", 2, ImGuiTableFlags_SizingStretchProp))
        {
            ImGui::TableSetupColumn("##状态", ImGuiTableColumnFlags_WidthStretch, 0.32f);
            ImGui::TableSetupColumn("##进度", ImGuiTableColumnFlags_WidthStretch, 0.68f);
            ImGui::TableNextRow();

            ImGui::TableSetColumnIndex(0);
            //运行状态胶囊
            ImGui::BeginGroup();
            状态胶囊(runner.is_running() ? "运行中" : "空闲", runner.is_running() ? 主色 : 次要色);
            ImGui::SameLine(0.0f, 10.0f);
            ImGui::TextColored(次要色, "已推进 %llu 帧", static_cast<unsigned long long>(运行状态 ? 运行状态->frames : 0u));
            ImGui::EndGroup();

            ImGui::TableSetColumnIndex(1);
            //进度条与计数
            const float 进度 = 总数 > 0 ? static_cast<float>(已完成) / static_cast<float>(总数) : 0.0f;
            const std::string 进度文本 = (总数 == 0 && 已完成 == 0)
                ? "等待运行" : (std::to_string(已完成) + " / " + std::to_string(总数));
            渐变进度条(进度, 进度文本);
            ImGui::TextColored(成功色, "通过 %llu", static_cast<unsigned long long>(通过数));
            ImGui::SameLine(0.0f, 18.0f);
            ImGui::TextColored(失败色, "失败 %llu", static_cast<unsigned long long>(失败数));
            ImGui::SameLine(0.0f, 18.0f);
            ImGui::TextColored(跳过色, "跳过 %llu", static_cast<unsigned long long>(跳过数));
            ImGui::SameLine(0.0f, 18.0f);
            ImGui::TextColored(次要色, "本轮耗时 %lld ms",
                static_cast<long long>(轮次表.empty() ? 0 : 轮次表.back().elapsed_ms));

            ImGui::EndTable();
        }

        //—— 运行控制条 ——
        //最近一次运行请求的提示（空表示无提示）
        static std::string 运行提示;

        if (ImGui::Button("运行选中"))
        {
            //按勾选结果生成用例清单；空清单不启动（不再隐式全跑）
            if (runner.request_run(model.selected_cases()))
                运行提示.clear();
            else
                运行提示 = "未选择任何用例：请勾选套件，或右键套件选「只选此项」";
        }
        ImGui::SameLine();
        //重跑失败（无失败则禁用）
        const std::vector<std::string> 失败清单 = 失败用例清单生成(用例表);
        const bool 有失败 = !失败清单.empty();
        ImGui::BeginDisabled(!有失败);
        if (ImGui::Button("重跑失败"))
        {
            //仅重跑本轮失败用例
            if (runner.request_run(失败清单))
                运行提示.clear();
        }
        ImGui::EndDisabled();
        ImGui::SameLine();
        if (ImGui::Button("清空结果"))
        {
            runner.clear_results();
            选中结果 = -1;
        }
        ImGui::SameLine();
        //停止：跑完当前轮后不再排队
        ImGui::BeginDisabled(!runner.is_running());
        if (ImGui::Button("停止"))
            runner.request_stop();
        ImGui::EndDisabled();
        ImGui::SameLine();
        //失败自动重试：轮末对失败用例重跑，重试通过记「不稳定」
        static int 重试次数 = 0;
        ImGui::SetNextItemWidth(108.0f);
        if (ImGui::Combo("##失败重试", &重试次数,
            "不重试\0重试 1 次\0重试 2 次\0重试 3 次\0"))
            runner.retry_set(重试次数);
        ImGui::SameLine(0.0f, 4.0f);
        ImGui::TextColored(次要色, "失败重试");
        ImGui::SameLine();
        ImGui::TextColored(次要色, "Enter 运行 / Esc 退出");

        //并行状态行（只读，来自配置与命令行）
        ImGui::TextColored(次要色, "%s", runner.parallel_summary().c_str());

        //空选择与启动被拒时的提示（已选非空且无提示时不占行）
        if (model.checked_case_count() == 0)
            ImGui::TextColored(失败色, "未选择任何用例：点套件复选框，或右键套件选「只选此项」");
        else if (!运行提示.empty())
            ImGui::TextColored(失败色, "%s", 运行提示.c_str());

        //测试包状态提示：缺失或列举失败时，常驻提醒
        if (不可用层数 > 0)
            ImGui::TextColored(失败色,
                "提示：%llu 个测试层级不可用（测试包缺失或列举失败），已在左栏隔离；重建对应测试工程后点「重新检测」",
                static_cast<unsigned long long>(不可用层数));

        //源码追踪：后台扫描中优先提示
        if (源码追踪_是否扫描中())
        {
            ImGui::TextColored(次要色, "源码追踪：后台扫描中…");
        }
        //扫描完成后再展示变更摘要
        else if (源码追踪_已启用())
        {
            const std::size_t 失效套件数 = 源码追踪_失效套件数();
            const std::size_t 失效包数 = 源码追踪_失效包数();
            if (失效套件数 > 0 || 失效包数 > 0)
                ImGui::TextColored(跳过色,
                    "提示：%zu 个套件、%zu 个测试包的关联源码已变更，已在左栏标记「源码变更」；点「重新检测」刷新",
                    失效套件数, 失效包数);
            else
            {
                const std::vector<std::string> 缺失包列表 = 源码追踪_基线缺失包列表();
                if (!缺失包列表.empty())
                {
                    std::string 文本 = "源码追踪已启用，尚无基线：";
                    for (std::size_t 序号 = 0; 序号 < 缺失包列表.size(); ++序号)
                    {
                        if (序号 != 0)
                            文本 += "、";
                        文本 += 缺失包列表[序号];
                    }
                    文本 += "（成功运行后建立）";
                    ImGui::TextColored(次要色, "%s", 文本.c_str());
                }
            }
        }

        //—— 主体：左选择树 / 中结果 / 右详情 ——
        const float 底部控制台高 = 178.0f;
        const float 页脚高 = 26.0f;
        const float 主体高 = (std::max)(ImGui::GetContentRegionAvail().y - 底部控制台高 - 页脚高 - 18.0f, 240.0f);

        ImGui::BeginChild("##主体", ImVec2(0.0f, 主体高), ImGuiChildFlags_None);
        {
            /*
            三栏宽度按占比分配：选择树（左）占大头，详情与日志（右）收窄，结果表（中）取剩余。
            上限 / 下限避免超宽屏把左栏拉成一条街、窄屏把中间挤没。
            */
            const float 栏间距 = 10.0f;
            const float 主体宽度 = ImGui::GetContentRegionAvail().x;
            float 左栏宽 = (std::clamp)(主体宽度 * 0.40f, 430.0f, 760.0f);
            float 右栏宽 = (std::clamp)(主体宽度 * 0.23f, 280.0f, 420.0f);
            float 中栏宽 = 主体宽度 - 左栏宽 - 右栏宽 - 栏间距 * 2.0f;
            //窗口过窄导致三栏最小宽度放不下时按比例压缩，避免右侧详情被裁切
            if (中栏宽 < 240.0f)
            {
                左栏宽 = 主体宽度 * 0.42f;
                右栏宽 = 主体宽度 * 0.24f;
                中栏宽 = (std::max)(主体宽度 - 左栏宽 - 右栏宽 - 栏间距 * 2.0f, 1.0f);
            }

            //左栏：测试范围
            卡片样式压入();
            ImGui::BeginChild("##左栏", ImVec2(左栏宽, 0.0f), ImGuiChildFlags_Borders);
            {
                卡片标题("测试范围", "勾选要运行的模块");

                if (ImGui::Button("全选"))
                    model.all_check();
                ImGui::SameLine();
                if (ImGui::Button("清空"))
                    model.all_clear();
                ImGui::SameLine();
                if (ImGui::Button("反选"))
                    model.check_invert();
                ImGui::SameLine();
                if (ImGui::Button("重新检测"))
                {
                    //重读各层级可用状态，并刷新源码追踪
                    层级状态已读 = false;
                    不可用已隔离 = false;
                    源码追踪_重新扫描_异步();
                }
                ImGui::SetNextItemWidth(-1.0f);
                ImGui::InputTextWithHint("##搜索", "搜索模块或用例名…", 搜索缓冲, sizeof(搜索缓冲));
                ImGui::TextColored(次要色, "已选 %zu / %zu",
                    model.checked_case_count(), model.case_count());
                ImGui::TextColored(次要色, "右键套件：只选此项 / 全选 / 清空");
                ImGui::Separator();

                //可滚动的层级分组树
                ImGui::BeginChild("##选择树", ImVec2(0.0f, 0.0f), ImGuiChildFlags_None);
                {
                    const std::string 关键词 = 搜索缓冲;

                    //不可用层级：单独置顶隔离（测试包缺失或列举失败）
                    if (不可用层数 > 0)
                    {
                        ImGui::TextColored(失败色, "不可用层级（已默认隔离，重建后再跑）");
                        ImGui::TextColored(次要色, "重建步骤：cmake --build <子工程>/out/build/x64-%s",
                            current_config_name());
                        for (const Layer_Version_State& 状态 : 层级状态)
                        {
                            if (!状态.outdated)
                                continue;
                            层级分组绘制(model, static_cast<std::size_t>(状态.layer), 关键词, 套件结果,
                                &状态, true, 运行提示);
                        }
                        ImGui::Separator();
                        ImGui::TextColored(成功色, "已同步层级");
                    }

                    //已同步层级：按枚举顺序分组
                    for (int 层级 = 0; 层级 < test_layer_count; ++层级)
                    {
                        //已在上方隔离区绘制过的层级跳过
                        bool 已隔离 = false;
                        for (const Layer_Version_State& 状态 : 层级状态)
                        {
                            if (状态.outdated && static_cast<int>(状态.layer) == 层级)
                            {
                                已隔离 = true;
                                break;
                            }
                        }
                        if (已隔离)
                            continue;
                        层级分组绘制(model, static_cast<std::size_t>(层级), 关键词, 套件结果, nullptr,
                            false, 运行提示);
                    }

                    //兜底：来源未识别的用例（正常不应出现，出现时仍允许运行）
                    if (model.layer_case_count(static_cast<std::size_t>(Test_Layer::Unknown)) > 0)
                        层级分组绘制(model, static_cast<std::size_t>(Test_Layer::Unknown), 关键词,
                            套件结果, nullptr, false, 运行提示);
                }
                ImGui::EndChild();
            }
            ImGui::EndChild();
            卡片样式弹出();

            ImGui::SameLine(0.0f, 栏间距);

            //中栏：运行总览 + 结果表
            卡片样式压入();
            ImGui::BeginChild("##中栏", ImVec2(中栏宽, 0.0f), ImGuiChildFlags_Borders);
            {
                卡片标题("运行总览", "当前轮结果");
                ImGui::Checkbox("只看失败", &只看失败);
                ImGui::SameLine(0.0f, 16.0f);
                ImGui::TextColored(次要色, "结果 %llu 条",
                    static_cast<unsigned long long>(用例表.size()));
                ImGui::Separator();

                //可见行（只看失败时过滤；保留快照索引供右侧详情联动）
                std::vector<std::size_t> 可见行;
                可见行.reserve(用例表.size());
                for (std::size_t 序号 = 0; 序号 < 用例表.size(); ++序号)
                {
                    //只看失败时跳过非失败用例
                    if (只看失败 && 用例表[序号].status != Case_Status::Failed)
                        continue;
                    可见行.push_back(序号);
                }

                if (ImGui::BeginTable("##结果表", 3,
                    ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY | ImGuiTableFlags_SizingStretchProp))
                {
                    ImGui::TableSetupColumn("状态", ImGuiTableColumnFlags_WidthFixed, 72.0f);
                    ImGui::TableSetupColumn("用例", ImGuiTableColumnFlags_WidthStretch);
                    ImGui::TableSetupColumn("耗时", ImGuiTableColumnFlags_WidthFixed, 82.0f);
                    ImGui::TableSetupScrollFreeze(0, 1);
                    ImGui::TableHeadersRow();

                    //结果集较大时只绘制可见行，避免每帧提交全部条目
                    ImGuiListClipper 裁剪;
                    裁剪.Begin(static_cast<int>(可见行.size()));
                    while (裁剪.Step())
                    {
                        for (int 行 = 裁剪.DisplayStart; 行 < 裁剪.DisplayEnd; ++行)
                        {
                            const std::size_t 序号 = 可见行[static_cast<std::size_t>(行)];
                            const Case_Result& 用例 = 用例表[序号];
                            ImGui::PushID(static_cast<int>(序号));
                            ImGui::TableNextRow();
                            ImGui::TableSetColumnIndex(0);
                            //不稳定用例单独用琥珀色标识
                            if (用例.不稳定)
                                状态胶囊("不稳定", 跳过色);
                            else
                                状态胶囊(状态文字(用例.status), 状态色(用例.status));
                            ImGui::TableSetColumnIndex(1);
                            //行选中（用于失败详情）
                            const std::string 行标签 = 用例.suite + "." + 用例.name;
                            const float 可用宽 = ImGui::GetContentRegionAvail().x;
                            if (ImGui::Selectable(行标签.c_str(), 选中结果 == static_cast<int>(序号),
                                ImGuiSelectableFlags_SpanAllColumns))
                                选中结果 = static_cast<int>(序号);
                            //超宽用例名悬停显示全文
                            if (ImGui::IsItemHovered() &&
                                ImGui::CalcTextSize(行标签.c_str()).x > 可用宽)
                                ImGui::SetTooltip("%s", 行标签.c_str());
                            ImGui::TableSetColumnIndex(2);
                            ImGui::TextColored(次要色, "%lld ms",
                                static_cast<long long>(用例.elapsed_ms));
                            ImGui::PopID();
                        }
                    }
                    ImGui::EndTable();
                }
            }
            ImGui::EndChild();
            卡片样式弹出();

            ImGui::SameLine(0.0f, 栏间距);

            //右栏：详情 / 轮次 / 日志
            卡片样式压入();
            ImGui::BeginChild("##右栏", ImVec2(0.0f, 0.0f), ImGuiChildFlags_Borders);
            {
                卡片标题("详情与历史");

                //选中用例详情
                if (选中结果 >= 0 && 选中结果 < static_cast<int>(用例表.size()))
                {
                    const Case_Result& 选中用例 = 用例表[static_cast<std::size_t>(选中结果)];
                    //不稳定用例单独用琥珀色标识
                    if (选中用例.不稳定)
                        状态胶囊("不稳定", 跳过色);
                    else
                        状态胶囊(状态文字(选中用例.status), 状态色(选中用例.status));
                    ImGui::SameLine(0.0f, 8.0f);
                    ImGui::TextColored(正文色, "%s", 选中用例.name.c_str());
                    ImGui::TextColored(次要色, "%s · %lld ms",
                        选中用例.suite.c_str(), static_cast<long long>(选中用例.elapsed_ms));
                    if (!选中用例.failures.empty())
                    {
                        ImGui::BeginChild("##失败详情", ImVec2(0.0f, 130.0f), ImGuiChildFlags_Borders);
                        for (const std::string& 消息 : 选中用例.failures)
                        {
                            //失败信息可能很长，按栏宽换行避免右侧裁切
                            ImGui::PushStyleColor(ImGuiCol_Text, 失败色);
                            ImGui::TextWrapped("%s", 消息.c_str());
                            ImGui::PopStyleColor();
                        }
                        ImGui::EndChild();
                    }
                }
                else
                {
                    ImGui::TextColored(次要色, "点击结果行查看详情");
                }

                ImGui::Separator();
                //轮次历史：每条一个堆叠比例条
                ImGui::TextColored(正文色, "轮次历史");
                if (轮次表.empty())
                    ImGui::TextColored(次要色, "尚未运行任何一轮测试");
                for (const Round_Summary& 汇总 : 轮次表)
                {
                    const ImVec2 起点 = ImGui::GetCursorScreenPos();
                    const ImVec2 尺寸(ImGui::GetContentRegionAvail().x, 18.0f);
                    ImGui::InvisibleButton(("##轮" + std::to_string(汇总.round)).c_str(), 尺寸);
                    ImDrawList* 列表 = ImGui::GetWindowDrawList();
                    const float 总 = static_cast<float>((std::max)(汇总.total,
                        static_cast<uint64_t>(1)));
                    float 偏移 = 0.0f;
                    //通过 / 失败 / 跳过 三段
                    const int 段数 = 3;
                    const uint64_t 数量[段数] = { 汇总.passed, 汇总.failed, 汇总.skipped };
                    const ImVec4 段色[段数] = { 成功色, 失败色, 跳过色 };
                    for (int 段 = 0; 段 < 段数; ++段)
                    {
                        const float 宽 = 尺寸.x * (static_cast<float>(数量[段]) / 总);
                        if (宽 > 0.0f)
                            列表->AddRectFilled(ImVec2(起点.x + 偏移, 起点.y),
                                ImVec2(起点.x + 偏移 + 宽, 起点.y + 8.0f),
                                ImGui::GetColorU32(段色[段]), 3.0f);
                        偏移 += 宽;
                    }
                    ImGui::SetCursorScreenPos(ImVec2(起点.x, 起点.y + 9.0f));
                    ImGui::PushStyleColor(ImGuiCol_Text, 次要色);
                    ImGui::TextWrapped(
                        "第 %llu 轮 · 通过 %llu / 失败 %llu / 跳过 %llu · %lld ms",
                        static_cast<unsigned long long>(汇总.round),
                        static_cast<unsigned long long>(汇总.passed),
                        static_cast<unsigned long long>(汇总.failed),
                        static_cast<unsigned long long>(汇总.skipped),
                        static_cast<long long>(汇总.elapsed_ms));
                    ImGui::PopStyleColor();
                }

                ImGui::Separator();
            }
            ImGui::EndChild();
            卡片样式弹出();
        }
        ImGui::EndChild();

        //—— 底部：gtest 输出镜像 ——
        ImGui::Spacing();
        卡片样式压入();
        ImGui::BeginChild("##控制台", ImVec2(0.0f, 底部控制台高), ImGuiChildFlags_Borders);
        {
            卡片标题("gtest 输出镜像", "与控制台同风格");
            ImGui::Checkbox("自动滚动", &自动滚动);
            ImGui::SameLine(0.0f, 16.0f);
            ImGui::TextColored(次要色, "%llu 行",
                static_cast<unsigned long long>(输出表.size()));
            ImGui::SameLine(0.0f);
            ImGui::BeginChild("##输出镜像", ImVec2(0.0f, 0.0f), ImGuiChildFlags_None,
                ImGuiWindowFlags_HorizontalScrollbar);
            {
                //绘制前记录是否贴底：用户上翻时不强制跟随新输出
                const bool 贴底 = ImGui::GetScrollY() + 4.0f >= ImGui::GetScrollMaxY();
                ImGuiListClipper 裁剪;
                裁剪.Begin(static_cast<int>(输出表.size()));
                while (裁剪.Step())
                {
                    for (int 行号 = 裁剪.DisplayStart; 行号 < 裁剪.DisplayEnd; ++行号)
                    {
                        const Output_Line& 行 = 输出表[static_cast<std::size_t>(行号)];
                        ImVec4 颜色(0.86f, 0.92f, 1.0f, 1.0f);
                        if (行.level == 3)
                            颜色 = 失败色;
                        else if (行.level == 2)
                            颜色 = 成功色;
                        else if (行.level == 4)
                            颜色 = 跳过色;
                        else if (行.level == 0)
                            颜色 = 次要色;
                        ImGui::TextColored(颜色, "%s", 行.text.c_str());
                    }
                }
                if (自动滚动 && 贴底)
                    ImGui::SetScrollHereY(1.0f);
            }
            ImGui::EndChild();
        }
        ImGui::EndChild();
        卡片样式弹出();

        //—— 页脚：渲染器帧统计 ——
        if (运行状态 != nullptr)
        {
            ImGui::TextColored(次要色,
                "帧 %llu · 主机 %.2f ms · GPU %.2f ms（%s） · 绘制 %llu/%llu · 实例 %llu · 后处理 %u 级",
                static_cast<unsigned long long>(运行状态->frames),
                运行状态->frame_ms,
                运行状态->gpu_ms,
                运行状态->gpu_supported ? "支持" : "不支持",
                static_cast<unsigned long long>(运行状态->drawn_items),
                static_cast<unsigned long long>(运行状态->draw_items),
                static_cast<unsigned long long>(运行状态->instances),
                运行状态->post_stages);
        }

        //—— 键盘快捷键：回车等同于「运行选中」 ——
        ImGuiIO& io = ImGui::GetIO();
        if (!io.WantTextInput && ImGui::IsKeyPressed(ImGuiKey_Enter))
        {
            //回车上等同于「运行选中」：空选择同样拒绝启动
            if (runner.request_run(model.selected_cases()))
                运行提示.clear();
            else
                运行提示 = "未选择任何用例：请勾选套件，或右键套件选「只选此项」";
        }
    }

    //测试操作界面绘制（多页面壳：顶栏 + 页签）
    void 测试界面_绘制(Test_Runner& runner, Test_Selection_Model& model, bool& exit_requested,
        const Ui_Runtime_Stats* 运行状态)
    {
        //基线更新后自动刷新源码追踪结果（后台，不阻塞界面）
        if (源码追踪_消费待刷新())
            源码追踪_重新扫描_异步();

        //背景：四角渐变 + 漂移光晕（每帧重绘）
        绘制渐变背景();

        //—— 顶栏：品牌 + 退出 ——
        if (ImGui::BeginTable("##顶栏品牌", 2, ImGuiTableFlags_SizingStretchProp))
        {
            ImGui::TableSetupColumn("##品牌", ImGuiTableColumnFlags_WidthStretch);
            ImGui::TableSetupColumn("##操作", ImGuiTableColumnFlags_WidthFixed, 220.0f);
            ImGui::TableNextRow();

            ImGui::TableSetColumnIndex(0);
            字号压入(26.0f);
            ImGui::TextColored(正文色, "白银纪元 · 测试控制台");
            ImGui::PopFont();
            ImGui::SameLine(0.0f, 12.0f);
            ImGui::TextColored(次要色, "分层测试 / 用例源码 / 源码追踪 / 运行历史");

            ImGui::TableSetColumnIndex(1);
            if (ImGui::Button("退出界面"))
                exit_requested = true;
            ImGui::SameLine();
            ImGui::TextColored(次要色, "Esc 退出");
            ImGui::EndTable();
        }

        //—— 页签：测试执行 / 用例源码 / 源码追踪 / 运行历史 ——
        if (ImGui::BeginTabBar("##页面页签", ImGuiTabBarFlags_None))
        {
            if (ImGui::BeginTabItem("测试执行"))
            {
                测试执行页绘制(runner, model, 运行状态);
                ImGui::EndTabItem();
            }
            if (ImGui::BeginTabItem("用例源码"))
            {
                用例源码页绘制();
                ImGui::EndTabItem();
            }
            if (ImGui::BeginTabItem("源码追踪"))
            {
                源码追踪页绘制();
                ImGui::EndTabItem();
            }
            if (ImGui::BeginTabItem("运行历史"))
            {
                运行历史页绘制(runner);
                ImGui::EndTabItem();
            }
            ImGui::EndTabBar();
        }

        //退出键只在按下沿生效（repeat=false），按住 Esc 不会逐帧退出
        //输入框聚焦时 Esc 用于取消输入，不触发退出
        ImGuiIO& io = ImGui::GetIO();
        if (!io.WantTextInput && ImGui::IsKeyPressed(ImGuiKey_Escape, false))
            exit_requested = true;
    }
}
