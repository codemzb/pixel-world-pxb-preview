; Minimal Simplified Chinese overlay for Inno Setup 6 (paired with compiler:Default.isl).
; Any omitted rare internal message falls back cleanly to Default.isl.

[LangOptions]
LanguageName=简体中文
LanguageID=$0804
LanguageCodePage=936
DialogFontName=Microsoft YaHei UI
DialogFontSize=9
WelcomeFontName=Microsoft YaHei UI
WelcomeFontSize=12

[Messages]
SetupAppTitle=安装 - %1
SetupWindowTitle=安装 - %1
UninstallAppTitle=卸载
UninstallAppFullTitle=%1 卸载

ButtonBack=< 上一步(&B)
ButtonNext=下一步(&N) >
ButtonInstall=安装(&I)
ButtonOK=确定
ButtonCancel=取消
ButtonYes=是(&Y)
ButtonYesToAll=全部是(&A)
ButtonNo=否(&N)
ButtonNoToAll=全部否(&L)
ButtonFinish=完成(&F)
ButtonBrowse=浏览(&B)...
ButtonWizardBrowse=浏览(&R)...
ButtonNewFolder=新建文件夹(&M)

SelectLanguageTitle=选择安装语言
SelectLanguageLabel=请选择安装过程中使用的语言：

WelcomeLabel1=欢迎使用 [name] 安装向导
WelcomeLabel2=这将在您的电脑上安装 [name/ver]。%n%n建议在继续之前关闭所有其他应用程序。

WizardSelectDir=选择目标位置
SelectDirDesc=您想将 [name] 安装在什么位置？
SelectDirLabel3=安装程序将把 [name] 安装到下列文件夹中。
SelectDirBrowseLabel=单击“下一步”继续。如果您想选择其他文件夹，请单击“浏览”。
DiskSpaceMBLabel=至少需要 [mb] MB 的可用磁盘空间。

WizardSelectTasks=选择附加任务
SelectTasksDesc=您想要安装程序执行哪些附加任务？
SelectTasksLabel2=请选择在安装 [name] 时要执行的附加任务，然后单击“下一步”。

WizardReady=准备安装
ReadyLabel1=安装程序现已准备好在您的电脑上安装 [name]。
ReadyLabel2a=单击“安装”继续此安装过程；如果想查看或更改设置，请单击“上一步”。
ReadyLabel2b=单击“安装”继续此安装过程。
ReadyMemoDir=目标位置：
ReadyMemoTasks=附加任务：

WizardPreparing=正在准备安装
PreparingDesc=安装程序正在准备将 [name] 安装到您的电脑上。

WizardInstalling=正在安装
InstallingLabel=正在将 [name] 安装到您的电脑上，请稍候。
StatusExtractFiles=正在提取文件...
StatusCreateIcons=正在创建快捷方式...
StatusCreateIniEntries=正在创建配置项...
StatusCreateRegistryEntries=正在创建注册表项...
StatusRegisterFiles=正在注册文件...
StatusSavingUninstall=正在保存卸载信息...
StatusRunProgram=正在完成安装...
StatusRollback=正在回滚更改...

FinishedHeadingLabel=已完成 [name] 安装向导
FinishedLabelNoIcons=安装程序已成功在您的电脑上安装了 [name]。
FinishedLabel=安装程序已成功在您的电脑上安装了 [name]。您可以通过选择已安装的图标来运行此应用程序。
ClickFinish=单击“完成”退出安装向导。

ExitSetupTitle=退出安装
ExitSetupMessage=安装尚未完成。如果现在退出，将不会安装此程序。%n%n您以后可以再次运行安装程序以完成安装。%n%n要退出安装程序吗？

ConfirmUninstall=确实要完全移除 %1 及其所有组件吗？
UninstallOnlyOnWin64=此安装只能在 64 位 Windows 上卸载。
UninstallStatusLabel=正在从您的电脑中移除 %1，请稍候。
UninstalledAll=已成功从您的电脑中移除 %1。
UninstalledMost=%1 卸载完成。%n%n某些元素无法被移除，您可以手动删除。
