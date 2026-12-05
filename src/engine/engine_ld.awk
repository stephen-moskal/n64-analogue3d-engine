# Builds build/<variant>/engine.ld from libdragon's n64.ld (see the Makefile):
# inserts the engine's placement fragments at fixed anchors and fails when an
# anchor is not found exactly once (a libdragon upgrade could move them).
#
#   awk -v hot_text=src/engine/hot_text.ld -v hot_data=src/engine/hot_data.ld \
#       -v tail=src/engine/tail.ld -f src/engine/engine_ld.awk n64.ld > engine.ld
#
#   hot_text.ld             after the boot code in .text         (code, D25)
#   hot_data.ld rodata_pad  before ".rodata : {"                  (data, D34)
#               rodata      after  ".rodata : {"
#               sdata_pad   before ".sdata : {"
#               sdata       after  "_gp = . + 0x8000;"
#               sbss_pad    before ".sbss : {"
#               sbss        after  "__bss_start = .;"
#               bss_pre     before ".bss : {"
#               bss         after  ".bss : {"
#   tail.ld     files       taken out of n64.ld's generic input patterns
#                           (EXCLUDE_FILE): .text .text.* .rdata .rodata
#                           .rodata.* .data .data.* .sdata .sdata.* .sbss
#                           .sbss.* .scommon .scommon.* .bss .bss* COMMON
#               text        after  "*(.gnu.linkonce.t.*)"     (Tiny3D last, Phase 4 T1)
#               rodata      before ".ctors : {"                (an output section of its own)
#               data        after  "*(.gnu.linkonce.d.*)"
#               sdata       after  "*(.gnu.linkonce.s.*)"
#               sbss        after  "*(.scommon.*)"
#               bss         after  "*(COMMON)"

# Print one part of a fragment file: the lines after "/* ==== <tag> ==== */"
# up to the next such marker (tag "" prints a file without markers whole)
function insert(file, tag,   line, on) {
    on = (tag == "")
    while ((getline line < file) > 0) {
        if (line ~ /^\/\* ==== [a-z_]+ ==== \*\/$/) {
            on = (line == "/* ==== " tag " ==== */")
            continue
        }
        if (on) print line
    }
    close(file)
}

# The non-blank lines of one part, joined by spaces
function part(file, tag,   line, on, out) {
    on = 0
    out = ""
    while ((getline line < file) > 0) {
        if (line ~ /^\/\* ==== [a-z_]+ ==== \*\/$/) {
            on = (line == "/* ==== " tag " ==== */")
            continue
        }
        if (on && line !~ /^[ \t]*$/) out = out (out == "" ? "" : " ") line
    }
    close(file)
    return out
}

BEGIN {
    if (tail != "") {
        tail_files = part(tail, "files")
        if (tail_files == "") no_files = 1
    }
}

# The tail's files out of n64.ld's generic input patterns: a section goes to
# the first rule that matches it, so these would take Tiny3D's sections
# before the tail parts could. The last generic line of .sbss and of .bss is
# also where their tail goes
tail_files != "" && /^[ \t]*\*\((\.text|\.text\.\*|\.rdata|\.rodata|\.rodata\.\*|\.data|\.data\.\*|\.sdata|\.sdata\.\*|\.sbss|\.sbss\.\*|\.scommon|\.scommon\.\*|\.bss|\.bss\*|COMMON)\)[ \t]*$/ {
    match($0, /\*\([^)]*\)/)
    name = substr($0, RSTART + 2, RLENGTH - 3)
    sub(/\*\(/, "*(EXCLUDE_FILE(" tail_files ") ")
    print
    excluded++
    if (name == ".scommon.*") { insert(tail, "sbss"); t_sbss++ }
    if (name == "COMMON") { insert(tail, "bss"); t_bss++ }
    next
}
tail != "" && /^[ \t]*\*\(\.gnu\.linkonce\.t\.\*\)[ \t]*$/ { print; insert(tail, "text"); t_text++; next }
tail != "" && /^[ \t]*\*\(\.gnu\.linkonce\.d\.\*\)[ \t]*$/ { print; insert(tail, "data"); t_data++; next }
tail != "" && /^[ \t]*\*\(\.gnu\.linkonce\.s\.\*\)[ \t]*$/ { print; insert(tail, "sdata"); t_sdata++; next }
tail != "" && /^[ \t]*\.ctors[ \t]*:[ \t]*\{[ \t]*$/ { insert(tail, "rodata"); print; t_rodata++; next }

/^[ \t]*\.rodata[ \t]*:[ \t]*\{[ \t]*$/ { insert(hot_data, "rodata_pad"); print; insert(hot_data, "rodata"); ro++; next }
/^[ \t]*\.data[ \t]*:[ \t]*\{[ \t]*$/   { insert(hot_data, "data_pad"); print; dp++; next }
/^[ \t]*__data_start[ \t]*=[ \t]*\.[ \t]*;[ \t]*$/ { print; insert(hot_data, "data"); dd++; next }
/^[ \t]*__bss_end[ \t]*=[ \t]*\.[ \t]*;[ \t]*$/ { insert(hot_data, "bss_end"); print; be++; next }
/^[ \t]*\.sdata[ \t]*:[ \t]*\{[ \t]*$/  { insert(hot_data, "sdata_pad"); print; sdp++; next }
/^[ \t]*_gp[ \t]*=[ \t]*\.[ \t]*\+[ \t]*0x8000;[ \t]*$/ { print; insert(hot_data, "sdata"); sd++; next }
/^[ \t]*\.sbss[ \t]*:[ \t]*\{[ \t]*$/   { insert(hot_data, "sbss_pad"); print; sp++; next }
/^[ \t]*__bss_start[ \t]*=[ \t]*\.[ \t]*;[ \t]*$/ { print; insert(hot_data, "sbss"); sb++; next }
/^[ \t]*\.bss[ \t]*:[ \t]*\{[ \t]*$/    { insert(hot_data, "bss_pre"); print; insert(hot_data, "bss"); bs++; next }
{ print }
/\*\(\.boot\)/ { boot = 1; next }
boot == 1 && /ALIGN\(16\)/ { insert(hot_text, ""); boot = 2 }

END {
    err = ""
    if (boot != 2) err = err " *(.boot)+ALIGN(16)"
    if (ro != 1) err = err " .rodata"
    if (dp != 1) err = err " .data"
    if (dd != 1) err = err " __data_start"
    if (be != 1) err = err " __bss_end"
    if (sdp != 1) err = err " .sdata"
    if (sd != 1) err = err " _gp"
    if (sp != 1) err = err " .sbss"
    if (sb != 1) err = err " __bss_start"
    if (bs != 1) err = err " .bss"
    if (tail != "") {
        if (no_files) err = err " (tail.ld: no files part)"
        if (excluded != 16) err = err " (" excluded + 0 " of the 16 generic input patterns)"
        if (t_text != 1) err = err " *(.gnu.linkonce.t.*)"
        if (t_rodata != 1) err = err " .ctors"
        if (t_data != 1) err = err " *(.gnu.linkonce.d.*)"
        if (t_sdata != 1) err = err " *(.gnu.linkonce.s.*)"
        if (t_sbss != 1) err = err " *(.scommon.*)"
        if (t_bss != 1) err = err " *(COMMON)"
    }
    if (err != "") {
        print "engine.ld: anchor(s) not found exactly once in n64.ld:" err > "/dev/stderr"
        exit 1
    }
}
