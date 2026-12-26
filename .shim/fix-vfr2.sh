#!/bin/bash
cd ~/edk2-mtk/Common/edk2/BaseTools/Source/C/VfrCompile

# Restore original GNUmakefile from git
git checkout -- GNUmakefile

# Only comment out the antlr/dlg BUILD rules and GENERATION rules
# Line numbers from original: antlr build ~56-57, dlg build ~59-60
# Generation rules: ~50-54
sed -i '/^Pccts\/antlr\/antlr:/,/^\tBIN_DIR/{s/^/#/}' GNUmakefile
sed -i '/^Pccts\/dlg\/dlg:/,/^\tBIN_DIR/{s/^/#/}' GNUmakefile
sed -i '/^VfrSyntax\.cpp EfiVfrParser\.cpp/{N;s/^/#/;}' GNUmakefile
sed -i '/^Pccts\/antlr\/antlr -CC/{s/^/#/}' GNUmakefile
sed -i '/^VfrLexer\.cpp VfrLexer\.h: Pccts/{N;s/^/#/;}' GNUmakefile
sed -i '/^Pccts\/dlg\/dlg -C2/{s/^/#/}' GNUmakefile

echo "=== Patched lines ==="
grep -n "^#" GNUmakefile | grep -i "antlr\|dlg\|Vfr"

echo ""
echo "=== Rebuilding BaseTools ==="
cd ~/edk2-mtk
make -C Common/edk2/BaseTools 2>&1 | tail -5
