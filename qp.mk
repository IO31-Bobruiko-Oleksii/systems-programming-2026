QP_LTO ?= 1
QP_SDPROBE ?= 0
QP_DEFS ?=
QP_BUILD ?= build/qp

.PHONY: build-qp
build-qp: image
	docker run --rm -v $(PWD):/workspace -w /workspace \
		--user $$(id -u):$$(id -g) $(IMAGE) \
		make -C firmware -f build_qp.mk all BUILD_DIR=$(QP_BUILD) QP_LTO=$(QP_LTO) QP_SDPROBE=$(QP_SDPROBE) QP_DEFS="$(QP_DEFS)"
