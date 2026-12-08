// Fixture of target_memory_check_detects (tests/cmake/CMakeLists.txt): the three lines with direct
// uses are found; the marked line, the FlashOptions / Stm32Memory members, the designated
// initializer, the string literal and the comment (target.flash) are not.
void fixture(const TargetProfile& target, const TargetProfile* other, Command command) {
    eraseCode(target.flash);
    checkRange(other->ram);
    if (target.flash.contains(range) && target.ram.empty()) {
    }
    search(target.ram); // target-range-ok: fixture
    use(command.flash.halt, memory.flash, memory.ram);
    TargetProfile copy{.flash = range, .ram = range};
    auto range = flashOf(target, part);
    log("hwio.flash target.ram");
}
