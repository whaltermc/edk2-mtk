@echo off
"C:\edk2-mtk\Common\edk2\BaseTools\Source\C\VfrCompile\Pccts\antlr\antlr.exe" -CC -ck 3 -k 2 -fl VfrParser.dlg -ft VfrTokens.h -o . %1
