CC ?= cc
ifeq ($(shell uname -s),Darwin)
GC_LDFLAGS = -Wl,-dead_strip
else
GC_LDFLAGS = -Wl,--gc-sections
endif

CFLAGS ?= -std=c11 -Wall -Wextra -Werror -I../include

.PHONY: test clean rel-check
test: rel-check
rel-check: build/rel_test
	./build/rel_test
	python3 test_rel_packer.py

build/rel_test: rel_test.c ../source/rel.c ../include/dnd_rel.h ../source/verified_copy.c ../source/managed_runtime.c ../source/stw.c ../source/gc_stw.c
	@mkdir -p build
	$(CC) $(CFLAGS) -pthread -DDND_FEATURE_REL $(filter %.c,$^) -o $@

test: card_blocks_test launch_context_test
test: native_main_failure_test native_main_minimal_test native_main_handoff_test audio_pcm_test card_only_test

native_main_minimal_test: NATIVE_FLAGS = -DDND_SELECTIVE_RUNTIME
native_main_handoff_test: NATIVE_FLAGS = -DDND_SELECTIVE_RUNTIME -DDND_FEATURE_DOL -DDND_FEATURE_CARD -DDND_FEATURE_NETWORK -DDND_NO_AUTONETWORK
native_main_failure_test native_main_minimal_test native_main_handoff_test: native_main_failure_test.c ../source/main.c ../include/dnd_runtime_features.h
	$(CC) $(CFLAGS) $(NATIVE_FLAGS) $< -o $@

audio_pcm_test: audio_native_test.c ../source/audio.c ../include/dnd_runtime_features.h
	$(CC) $(CFLAGS) -D_DARWIN_C_SOURCE -DDND_SELECTIVE_RUNTIME -DDND_FEATURE_AUDIO $< ../source/audio.c -lm -o $@

card_only_test: card_only_test.c ../source/storage.c ../source/managed_runtime.c ../include/dnd_runtime_features.h
	$(CC) $(CFLAGS) -DDND_SELECTIVE_RUNTIME -DDND_FEATURE_CARD $(filter %.c,$^) -o $@

launch_context_test: launch_context_test.c ../source/launch.c ../include/dnd_launch.h
	$(CC) $(CFLAGS) $< -o $@

card_blocks_test: card_blocks_test.c ../include/dnd_card_blocks.inc
	$(CC) $(CFLAGS) card_blocks_test.c -o $@

test: platform_font_test model_uv_topology_test aram_broker_test
test: defrag_ownership_test defrag_planner_test verified_copy_test evacuation_journal_test evacuation_test
test: defrag_batch_test defrag_rebuild_test
test: raw_move_codec_test
test: raw_move_test
test: raw_move_safety_test

raw_move_safety_test: raw_move_safety_test.c ../source/raw_move.c ../source/raw_move_fs.c ../source/raw_move_codec.c ../source/defrag_allocation.c ../source/verified_copy.c
	$(CC) $(CFLAGS) $^ -o $@

raw_move_test: raw_move_test.c ../source/raw_move.c ../source/raw_move_fs.c ../source/raw_move_codec.c ../source/defrag_allocation.c ../source/verified_copy.c
	$(CC) $(CFLAGS) $^ -o $@

raw_move_codec_test: raw_move_codec_test.c ../source/raw_move_codec.c ../source/verified_copy.c
	$(CC) $(CFLAGS) $^ -o $@

defrag_rebuild_test: defrag_rebuild_test.c ../source/defrag_rebuild.c
	$(CC) $(CFLAGS) $^ -o $@

defrag_batch_test: defrag_batch_test.c ../source/defrag_batch.c ../source/evacuation.c ../source/evacuation_journal.c ../source/verified_copy.c
	$(CC) $(CFLAGS) $^ -o $@

evacuation_journal_test: evacuation_journal_test.c ../source/evacuation_journal.c ../source/verified_copy.c
	$(CC) $(CFLAGS) $^ -o $@

evacuation_test: evacuation_test.c ../source/evacuation.c ../source/evacuation_journal.c ../source/verified_copy.c
	$(CC) $(CFLAGS) $^ -o $@

verified_copy_test: verified_copy_test.c ../source/verified_copy.c
	$(CC) $(CFLAGS) $^ -o $@

defrag_ownership_test: defrag_ownership_test.c ../source/defrag_allocation.c
	$(CC) $(CFLAGS) $^ -o $@

defrag_planner_test: defrag_planner_test.c ../source/defrag_planner.c
	$(CC) $(CFLAGS) $^ -o $@

test: card_manager_test mesh_streams_test display_mode_test graphics_resource_boundaries_test graphics_phase_two_test graphics_submission_test render_state_gx_test overlay_list_test array_fast_test indexed_mesh_gx_test canvas_rectangle_test texture_reuse_test throughput_runtime_test asset_native_test mesh_range_test native_buffer_crc_test file_optimize_test file_extents_test gcloader_test defrag_allocation_test contiguous_write_test managed_runtime_tests fst_test card_transaction_test aram_test overlay_test overlay_debug_test debug_heartbeat_test network_link_test worker_test stw_test input_native_test debug_automation_test asset_corpus_abi_test jsystem_fixture_telemetry_test asset_compat_test input_overlay_test input_gamecube_test hardware_gamecube_test disc_mount_test dol_test
	./card_blocks_test
	./card_manager_test
	./mesh_streams_test
	./display_mode_test
	./full_aa_test
	./platform_font_test
	./model_uv_topology_test
	./graphics_resource_boundaries_test
	./graphics_phase_two_test
	./graphics_submission_test
	./render_state_gx_test
	./overlay_list_test
	./array_fast_test
	./indexed_mesh_gx_test
	./canvas_rectangle_test
	./texture_reuse_test
	./throughput_runtime_test
	./asset_native_test
	./mesh_range_test
	./native_buffer_crc_test
	./file_optimize_test
	./file_extents_test
	./gcloader_test
	./defrag_allocation_test
	./defrag_ownership_test
	./defrag_planner_test
	./verified_copy_test
	./evacuation_journal_test
	./evacuation_test
	./defrag_batch_test
	./defrag_rebuild_test
	./raw_move_codec_test
	./raw_move_test
	./raw_move_safety_test
	./contiguous_write_test
	./managed_runtime_tests
	./fst_test
	./card_transaction_test
	./aram_test
	./aram_broker_test
	./overlay_test
	./overlay_debug_test
	./debug_heartbeat_test
	./network_link_test
	./worker_test
	./stw_test
	./input_native_test
	./debug_automation_test
	./asset_corpus_abi_test
	./jsystem_fixture_telemetry_test
	./asset_compat_test
	./input_overlay_test
	./input_gamecube_test
	./hardware_gamecube_test
	./disc_mount_test
	./dol_test
	./launch_context_test
	./native_main_failure_test
	./native_main_minimal_test
	./native_main_handoff_test
	./audio_pcm_test
	./card_only_test

platform_font_test: platform_font_test.c ../source/platform_font.c ../source/platform_font_pages.c ../source/draw_resources.c ../include/dnd_platform_font.h ../include/dnd_platform_font_pages.h platform_font_stub/ogc/system.h
	$(CC) $(CFLAGS) -DDND_PLATFORM_FONT_TEST -Iplatform_font_stub -ffunction-sections -fdata-sections $(filter %.c,$^) $(GC_LDFLAGS) -lm -o $@

model_uv_topology_test: model_uv_topology_test.c ../source/model_uv_topology.c ../include/dnd_model_uv_topology.h
	$(CC) $(CFLAGS) $(filter %.c,$^) -o $@

file_optimize_test: file_optimize_test.c ../source/file_optimize.c ../source/verified_copy.c
	$(CC) $(CFLAGS) $^ -o $@

file_extents_test: file_extents_test.c ../source/file_extents.c
	$(CC) $(CFLAGS) $^ -o $@

gcloader_test: gcloader_test.c ../source/gcloader.c
	$(CC) $(CFLAGS) $^ -o $@

defrag_allocation_test: defrag_allocation_test.c ../source/defrag_allocation.c
	$(CC) $(CFLAGS) $^ -o $@

contiguous_write_test: contiguous_write_test.c ../source/contiguous_write.c
	$(CC) $(CFLAGS) $^ -o $@

dol_test: dol_test.c ../source/dol.c ../source/managed_runtime.c ../source/stw.c ../source/gc_stw.c
	$(CC) $(CFLAGS) -pthread $^ -o $@

disc_mount_test: disc_mount_test.c ../source/disc_gamecube.c ../source/fst_gamecube.c ../source/fst.c ../source/iso_file.c
	$(CC) $(CFLAGS) -D_DEFAULT_SOURCE -DDND_GAMECUBE_STORAGE -Idisc_sdk $^ -o $@

hardware_gamecube_test: hardware_gamecube_test.c ../source/hardware.c
	$(CC) $(CFLAGS) -DDND_GAMECUBE_STORAGE -Ihardware_sdk $^ -o $@

input_gamecube_test: input_gamecube_test.c ../source/input_gamecube.c
	$(CC) $(CFLAGS) -Iinput_sdk $^ -o $@

input_overlay_test: input_native_test.c input_test_backend.c ../source/input.c ../source/performance.c
	$(CC) $(CFLAGS) -DDND_SAMPLE_CONTROLS $^ -lm -o $@

asset_corpus_abi_test: asset_corpus_abi_test.c ../source/asset_corpus.c
	$(CC) $(CFLAGS) -DDND_DEBUG_AUTOMATION $^ -o $@

jsystem_fixture_telemetry_test: jsystem_fixture_telemetry_test.c ../source/asset_fixture.c
	$(CC) $(CFLAGS) -DDND_DEBUG_AUTOMATION $^ -o $@

asset_compat_test: asset_compat_test.c ../source/asset_compat.c
	$(CC) $(CFLAGS) -DDND_DEBUG_AUTOMATION $^ -o $@

debug_automation_test: debug_automation_test.c input_test_backend.c ../source/input.c ../source/debug_automation.c
	$(CC) $(CFLAGS) -DDND_DEBUG_AUTOMATION $^ -lm -o $@

input_native_test: input_native_test.c input_test_backend.c ../source/input.c
	$(CC) $(CFLAGS) $^ -lm -o $@

managed_runtime_tests: managed_runtime_tests.c ../source/managed_runtime.c ../source/bcl.c ../source/stw.c ../source/gc_stw.c
	$(CC) $(CFLAGS) -pthread $^ -o $@

fst_test: fst_test.c ../source/fst.c
	$(CC) $(CFLAGS) $^ -o $@

card_transaction_test: card_transaction_test.c ../source/card_transaction.c
	$(CC) $(CFLAGS) $^ -o $@

aram_test: aram_test.c ../source/aram.c
	$(CC) $(CFLAGS) -DDND_ARAM_TEST $^ -o $@

aram_broker_test: aram_broker_test.c ../source/aram.c
	$(CC) $(CFLAGS) -DDND_ARAM_TEST $^ -o $@

stw_test: stw_test.c ../source/stw.c
	$(CC) $(CFLAGS) -pthread $^ -o $@

worker_test: worker_test.c ../source/worker.c
	$(CC) $(CFLAGS) -pthread $^ -o $@

overlay_test: overlay_test.c ../source/performance.c ../source/console_overlay.c
	$(CC) $(CFLAGS) $^ -lm -o $@

overlay_debug_test: overlay_test.c ../source/performance.c ../source/console_overlay.c ../source/debug_heartbeat.c
	$(CC) $(CFLAGS) -DDND_DEBUG_TELEMETRY $^ -lm -o $@

network_link_test: network_link_test.c ../source/network_link_gamecube.c
	$(CC) $(CFLAGS) -DGEKKO -DHW_DOL -Inetwork_link_sdk $^ -o $@

debug_heartbeat_test: debug_heartbeat_test.c ../source/debug_heartbeat.c ../source/performance.c
	$(CC) $(CFLAGS) -DDND_DEBUG_TELEMETRY $^ -o $@

ifeq ($(shell uname -s),Darwin)
CRC_DEAD_STRIP = -Wl,-dead_strip
else
CRC_DEAD_STRIP = -Wl,--gc-sections
endif
native_buffer_crc_test: native_buffer_crc_test.c ../source/draw_resources.c
	$(CC) $(CFLAGS) -ffunction-sections -fdata-sections $^ $(CRC_DEAD_STRIP) -lm -o $@
mesh_range_test: mesh_range_test.c ../source/draw_resources.c
	$(CC) $(CFLAGS) -ffunction-sections -fdata-sections $^ $(CRC_DEAD_STRIP) -lm -o $@
canvas_rectangle_test: canvas_rectangle_test.c ../source/draw_resources.c
	$(CC) $(CFLAGS) -ffunction-sections -fdata-sections $^ $(CRC_DEAD_STRIP) -lm -o $@

texture_reuse_test: texture_reuse_test.c ../source/draw_resources.c
	$(CC) $(CFLAGS) -ffunction-sections -fdata-sections $^ $(CRC_DEAD_STRIP) -lm -o $@

clean:
	rm -f build/rel_test
	rm -f native_main_failure_test native_main_minimal_test native_main_handoff_test audio_pcm_test card_only_test
	rm -f card_blocks_test
	rm -f raw_move_codec_test
	rm -f raw_move_test
	rm -f raw_move_safety_test
	rm -f defrag_ownership_test defrag_planner_test verified_copy_test
	rm -f evacuation_journal_test evacuation_test
	rm -f defrag_batch_test
	rm -f defrag_rebuild_test
	rm -f card_manager_test
	rm -f platform_font_test model_uv_topology_test
	rm -f display_mode_test full_aa_test
	rm -f graphics_resource_boundaries_test
	rm -f graphics_phase_two_test graphics_submission_test render_state_gx_test canvas_rectangle_test indexed_mesh_gx_test array_fast_test overlay_list_test
	rm -f texture_reuse_test
	rm -f asset_native_test throughput_runtime_test
	rm -f mesh_streams_test mesh_range_test native_buffer_crc_test
	rm -f file_optimize_test file_extents_test gcloader_test defrag_allocation_test contiguous_write_test dol_test launch_context_test
	rm -f managed_runtime_tests fst_test card_transaction_test aram_test overlay_test overlay_debug_test debug_heartbeat_test network_link_test worker_test stw_test input_native_test debug_automation_test asset_corpus_abi_test jsystem_fixture_telemetry_test asset_compat_test input_overlay_test input_gamecube_test hardware_gamecube_test disc_mount_test
	rm -f aram_broker_test

asset_native_test: asset_native_test.c ../source/storage.c ../source/draw_resources.c ../source/managed_runtime.c ../source/stw.c ../source/gc_stw.c ../source/file_optimize.c ../source/file_extents.c ../source/contiguous_write.c ../source/verified_copy.c
	$(CC) $(CFLAGS) -Dread=dnd_asset_test_read -pthread -ffunction-sections -fdata-sections $^ $(GC_LDFLAGS) -lm -o $@

throughput_runtime_test: throughput_runtime_test.c ../source/async_runtime.c ../source/managed_runtime.c ../source/stw.c ../source/gc_stw.c
	$(CC) $(CFLAGS) -pthread -ffunction-sections -fdata-sections $^ $(GC_LDFLAGS) -lm -o $@

indexed_mesh_gx_test: indexed_mesh_gx_test.c ../include/dnd_indexed_mesh.inc
	$(CC) $(CFLAGS) indexed_mesh_gx_test.c -o $@

array_fast_test: array_fast_test.c ../source/managed_runtime.c ../source/stw.c ../source/gc_stw.c
	$(CC) $(CFLAGS) -pthread $^ -o $@

overlay_list_test: graphics_phase_two_test graphics_submission_test render_state_gx_test overlay_list_test.c ../include/dnd_overlay_list.h
	$(CC) $(CFLAGS) overlay_list_test.c -o $@

render_state_gx_test: graphics_phase_two_test graphics_submission_test render_state_gx_test.c ../include/dnd_render_gx.inc ../include/dnd_render_state.h
	$(CC) $(CFLAGS) render_state_gx_test.c -lm -o $@

graphics_submission_test: graphics_phase_two_test graphics_submission_test.c ../source/draw_resources.c
	$(CC) $(CFLAGS) -ffunction-sections -fdata-sections graphics_submission_test.c ../source/draw_resources.c $(GC_LDFLAGS) -lm -o $@

graphics_phase_two_test: graphics_phase_two_test.c ../source/draw_resources.c
	$(CC) $(CFLAGS) -ffunction-sections -fdata-sections $^ $(GC_LDFLAGS) -lm -o $@

graphics_resource_boundaries_test: graphics_resource_boundaries_test.c ../source/draw_resources.c
	$(CC) $(CFLAGS) -ffunction-sections -fdata-sections $^ $(GC_LDFLAGS) -lm -o $@

display_mode_test: mesh_streams_test display_mode_test.c ../include/dnd_display_gx.inc ../include/dnd_framebuffer_gx.inc
	$(CC) $(CFLAGS) display_mode_test.c -o $@

.PHONY: system_firmware_native_test
system_firmware_native_test:
	$(CC) $(CFLAGS) -DDND_FIRMWARE_TEST system_firmware_native_test.c ../source/system_firmware.c -o /tmp/dnd-system-firmware-native-test
	/tmp/dnd-system-firmware-native-test
	/tmp/dnd-system-firmware-native-test --frozen-clock
test: system_firmware_native_test

mesh_streams_test: mesh_streams_test.c ../source/draw_resources.c ../include/dnd_mesh_streams.inc
	$(CC) $(CFLAGS) -ffunction-sections -fdata-sections mesh_streams_test.c ../source/draw_resources.c $(GC_LDFLAGS) -lm -o $@

card_manager_test: card_manager_test.c ../source/card_manager.c ../include/dnd_card_serials.inc card_sdk/ogc/system.h
	$(CC) $(CFLAGS) -DDND_GAMECUBE_STORAGE -Icard_sdk card_manager_test.c ../source/card_manager.c -o $@

full_aa_test: full_aa_test.c ../include/dnd_full_aa.h
	$(CC) $(CFLAGS) full_aa_test.c -lm -o $@
test: full_aa_test
