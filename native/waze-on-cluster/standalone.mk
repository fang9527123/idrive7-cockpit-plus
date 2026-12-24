# SPDX-License-Identifier: GPL-3.0-or-later
# Local WOC package only. No catalog, release or OTA steps.
UP := build/pinned
WOC := $(UP)/native/waze-on-cluster
PIN := 115018dc7125637cb7fa9edf005df454716afea9
BASE_TREE := b4e4bc91d44f83b4263ab5a71e44c723a62b745c
SOURCES := Makefile component.json waze-on-cluster.conf $(wildcard src/*.cpp src/*.h test/*.cpp)

.PHONY: test prepare target package
test: prepare
	$(MAKE) -C $(WOC) test

# Fetch the pinned history (including reachable tags for rollback tests),
# never upstream HEAD. Keep the 2.9.8 baseline in the scratch index so
# `git diff` there shows only our source changes.
$(UP)/.git/fullview-ready:
	@test ! -e $(UP)/.git || { echo 'Expected a clean scratch checkout at $(UP)'; exit 1; }
	git init -q $(UP)
	git -C $(UP) fetch -q --no-tags https://github.com/robertnisipeanu/idrive-apps.git $(PIN) \
		'refs/tags/waze-on-cluster@*:refs/tags/waze-on-cluster@*'
	git -C $(UP) checkout -q --detach $(PIN)
	git -C $(UP) tag --no-merged HEAD | xargs -r git -C $(UP) tag -d
	node ../fullview-patch.js --idrive-apps $(UP)
	node -e "require('assert').strictEqual(require('./$(WOC)/component.json').version, '2.9.8')"
	git -C $(UP) add -u
	test "$$(git -C $(UP) write-tree --prefix=native/waze-on-cluster/)" = "$(BASE_TREE)"
	touch $@

prepare: $(UP)/.git/fullview-ready
	@test ! ../fullview-patch.js -nt $< || { echo 'FullView changed: use a fresh build directory'; exit 1; }
	test "$$(git -C $(UP) rev-parse HEAD)" = "$(PIN)"
	test "$$(git -C $(UP) write-tree --prefix=native/waze-on-cluster/)" = "$(BASE_TREE)"
	cp --parents -p $(SOURCES) $(WOC)/

target: prepare
	$(MAKE) -C $(WOC) target

package: prepare
	node $(UP)/release/tool_artifact.js $(WOC) --out build/out
	sha256sum build/out/waze-on-cluster@2.9.9.tgz
