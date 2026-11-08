:orphan:

Axiom reStructuredText 文档
===========================

从 ``index.rst`` 开始阅读。所有章节使用标准 reStructuredText 编写，可直接在支持
RST 的编辑器中预览，也可以作为 Sphinx 文档树的入口。

正文按“规则、完整实验、预期结果、边界与排错”组织。局部片段与完整程序需要明确区分，
历史测量保留原环境，可选模块标注安装条件；术语和阅读路线见 ``reading-guide.rst``。
显式诊断清单由 ``python tools/docs/diagnostics.py`` 维护，
``python tools/docs/test_docs.py`` 校验其覆盖、原文来源和实验代码是否同步。

