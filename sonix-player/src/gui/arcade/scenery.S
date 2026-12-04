.section .rodata.scene_cliffs,"a",@progbits
.balign 4
.global scene_cliffs
scene_cliffs:
.incbin "assets/arcade/cliffs.rgb565"

.section .rodata.scene_crystal,"a",@progbits
.balign 4
.global scene_crystal
scene_crystal:
.incbin "assets/arcade/crystal.rgb565"

.section .rodata.scene_reef,"a",@progbits
.balign 4
.global scene_reef
scene_reef:
.incbin "assets/arcade/reef.rgb565"

.section .rodata.scene_enamel,"a",@progbits
.balign 4
.global scene_enamel
scene_enamel:
.incbin "assets/arcade/enamel.rgb565"

.section .rodata.stone_limestone,"a",@progbits
.balign 4
.global stone_limestone
stone_limestone:
.incbin "assets/arcade/limestone.rgb565"

.section .rodata.stone_column,"a",@progbits
.balign 4
.global stone_column
stone_column:
.incbin "assets/arcade/column.rgb565"

.section .rodata.player_sleeve_pixels,"a",@progbits
.balign 4
.global player_sleeve_pixels
player_sleeve_pixels:
.incbin "assets/player/sleeve.rgb565"

.section .note.GNU-stack,"",@progbits
