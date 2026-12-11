GitHub 与 GitLab CI/CD
============================================================

本章说明 SDK 的持续集成、产物下载与手动发布。本次配置不更改 SDK 版本或创建版本标签。

默认流水线
------------------------------------------------------------

``.github/workflows/ci.yml`` 用于 GitHub Actions；根目录 ``.gitlab-ci.yml`` 用于 GitLab。
提交、PR/MR 和版本标签会触发验证，GitHub 也支持手动运行。
GitLab 对已有 MR 的分支推送避免重复创建分支流水线。

先执行配置、发布脚本和文档回归，再运行两组 SDK 作业：

* Windows x64：Release。
* Linux x64：Release。

两组共用 ``tools/ci/run.ps1``，顺序为配置、编译、CTest、安装和归档。
Release 会先构建编译器与 AOT 引导工具，生成重写内核目标文件，再构建最终 SDK。
编译警告视为错误，CTest 使用 ``--no-tests=error``，不会把未注册任何测试当作成功。
任一阶段失败都会停止，失败的作业不安装或发布 SDK，也不保留上次成功的旧归档。
每次执行结束清理 build/bootstrap 缓存，保留报告、日志和成功归档。

输出位于 ``.ci-out/<平台>-x64-<配置>/``：

* ``junit.xml``：CTest 的 JUnit 报告。
* ``logs/*.log``：自举、配置、编译、测试及安装日志。
* ``axiom-windows-x64-<配置>.zip``、``axiom-linux-x64-<配置>.tar.gz``：验证成功后的完整 SDK。

归档根目录含 bin、lib、include 和 build-info.json。
build-info.json 记录既有 SDK 版本、平台、配置、架构及 CI 提交号。
Linux 使用 tar.gz 保留工具的可执行权限，Windows 使用 ZIP。
两平台普通作业产物保留 14 天；日志和测试报告在失败时仍尝试上传。
GitLab 在流水线测试页面显示 JUnit；GitHub 可从作业 Artifacts 下载报告与 SDK。

Linux 隐藏输出目录的路径检查使用 ``Get-Item -Force``，支持重复运行、缓存清理和失败重试。
CI 入口只接受 Release；Debug 参数会被拒绝，本地常规构建脚本不受影响。

Runner 要求
------------------------------------------------------------

GitHub 使用 ``ubuntu-24.04`` 与 ``windows-2022`` 托管 Runner。
Windows 需要 Visual Studio 2022 或更新版本的 x64 C++ 工具、Windows SDK、
ml64、link、rc、mt，以及 CMake 3.24+、Ninja 1.11+、Git、Python 和 PowerShell 7。
已有正确开发者环境时直接使用；否则脚本通过 vswhere 初始化 x64 MSVC 环境。
自建机器需要将 Ninja 加入 PATH，且建议使用与托管 Runner 相同的 VS 2022 工具链。

GitLab 需要可运行 x64 Ubuntu 24.04 镜像的 Linux Docker Runner；Linux 作业通过
``tools/ci/setup-linux.sh`` 先检查现有工具。全部兼容时只输出版本与能力检查结果，
不运行 apt、刷新软件源或下载依赖；因此预装镜像不需要安装权限或安装阶段的网络访问。
仅缺少工具时安装对应包，缺少 PowerShell 时才配置 Microsoft 软件源。
已有工具版本过低、版本无法查询或 C++20 检查失败时直接报错，要求维护者更新 Runner，
不擅自升级已有工具。安装完成后再次检查，避免把安装成功误当作工具可用。

Linux 检查下限为 CMake/CTest 3.24、Ninja 1.11、Git 2.34、Make 4.3、
GNU as/ld 2.38、tar 1.34、curl 7.81、Python 3.10、PyYAML 6.0、PowerShell 7.0；
同时实际编译 C++20 标准库语法，检查 CA 证书文件。
共享构建入口也校验 Windows/Linux 的 CMake、CTest、Ninja 版本，Windows 保留
已有 MSVC 环境复用及缺少开发者环境时的初始化逻辑，不下载安装 Visual Studio。
GitHub 配置验证作业优先复用现有 Python 和 PyYAML，缺少时才安装。

GCC 曾在 ``emit_function`` 的 VRP 阶段发生内部编译器崩溃。
该函数针对 GCC 使用 ``optimize("no-tree-vrp")`` 局部规避，其他函数和优化保持原设置；
Clang/MSVC 不使用此属性。此措施作用于构建 AOT 工具自身，不关闭 Axiom 的 AOT 优化。
版本检查不能保证编译器没有内部缺陷，仍需通过实际 Release 编译和测试验证。

GitLab 按单个平台标签选择 Runner：Linux 使用 ``tags: [linux]``，
Windows 使用 ``tags: [windows]``。配置验证、Linux 构建和发布作业均使用 Linux 标签；
Windows 构建使用 Windows 标签。Windows Runner 仍需使用 pwsh shell 和 x64 工具链，
但不要求额外的 x64 或 powershell 标签。GitLab 默认每个构建使用 4 个并行任务；
GitLab 可设置 ``CI_BUILD_JOBS`` 修改并行数。

两平台均不初始化子模块，因为当前 .gitmodules 的 IDEP/wix 地址指向 localhost，
云端不能使用。此流水线只构建 SDK，不构建独立 IDE 插件或 WiX MSI。
这些仓库需先配置可访问的远程地址，再另外接入其构建与权限。

手动发布
------------------------------------------------------------

普通提交和标签推送只验证、归档，不自动创建公开 Release。
发布前，标签必须包含流水线配置，且等于配置头文件中现有 VERSION 的 ``v`` 前缀形式，
例如 VERSION 为 1.29.0 时使用 v1.29.0。
旧标签不会因后来添加配置而自动补运行。本次不会创建、移动或推送任何标签。

GitHub 合并配置后，可以在对应版本标签上手动运行工作流并启用 publish_release。
也可使用已登录的 GitHub CLI：

.. code-block:: text

   gh workflow run ci.yml --ref v1.29.0 -f publish_release=true

全部构建通过后，release 作业才取得 contents:write 权限并创建 Release。
默认构建作业只获得 contents:read；不需要保存个人访问令牌。
组织策略仍需允许该手动作业写入 Releases。

GitLab 先将版本标签设为受保护标签，待两组构建通过后，手动启动
``publish:release``。它使用 CI_JOB_TOKEN 上传两平台 Release 归档 与 SHA256SUMS.txt
到项目 Generic Package Registry，再创建引用这些持久文件的 Release。
项目必须启用 Package Registry，且平台策略允许作业令牌调用相应 API。

``tools/ci/publish.py`` 在上传前检查两平台归档、配置、版本和提交信息。
归档缺失、重复、标签不匹配或来自其他提交都会失败。
已经存在的正式 Release 不会被覆盖；发布中途失败时可能留下未被 Release 引用的包文件，
可以在 Package Registry 检查后重试。版本与标签的管理仍由维护者负责。

本地验证
------------------------------------------------------------

配置测试需要 Python 与 PyYAML，原生阶段需要上述工具链：

.. code-block:: text

   python -m pip install PyYAML==6.0.2
   python -m unittest discover -s tools/ci -p "test_*.py" -v
   pwsh -NoProfile -File tools/ci/test-run.ps1
   pwsh -NoProfile -File tools/ci/run.ps1 -Configuration Release -Jobs 2

配置测试以模拟网络和工具检查发布顺序、失败停止、旧产物移除和报告生成，
不会调用远程发布 API。实际云端 Runner 注册、仓库 Actions 开关和保护标签策略需要
维护者在相应平台完成；只提交配置文件不会替代这些服务端设置。

官方参考：`GitHub artifact 操作 <https://github.com/actions/upload-artifact>`_、
`GitLab CI YAML <https://docs.gitlab.com/ci/yaml/>`_、
`GitLab Generic Packages <https://docs.gitlab.com/user/packages/generic_packages/>`_。

2026-12-10 跨平台 Release 验证
------------------------------------------------------------

本次使用共享 CI 入口，以 4 个并行任务从自举开始验证 Windows x64 与 Linux x64。
Windows 使用 MSVC 19.52；Linux 使用 Ubuntu 24.04 容器及 GCC 13.3。
测试包含真实原生编译、CTest、安装和 SDK 归档，而非仅检查 YAML 或模拟工具。
最终 Windows 的 99 项启用测试全部通过，CTest 用时 23.96 秒；Linux 的 90 项启用测试
全部通过，CTest 用时 7.70 秒。这些时间仅为测试阶段，不含编译时间。
两侧均成功生成 SDK 归档，并自动清理 build/bootstrap 缓存。

实测修复了标准库 PowerShell 脚本删除隐藏锁目录时缺少 ``-Force`` 的问题。
Bash 构建测试夹具补齐 ``build-options.sh``；静默输出和匿名符号测试根据平台选择
Windows 的 ``.asm`` 或 Linux 的 ``.s``，继续验证 AOT 的实际行为。
新增成功归档、Release 平台元数据、JUnit 保留及锁目录清理检查。

两平台已有的实体标准库测试在缺少相应源码时仍按原配置禁用；不会将其计为通过。
本地构建验证不替代 GitHub/GitLab 服务端权限、Runner 注册或网络连通性检查。
SDK 版本保持 1.29.0，不创建版本标签。
