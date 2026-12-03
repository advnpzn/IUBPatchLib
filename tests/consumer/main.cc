#include <iubpatch/create.h>
#include <iubpatch/apply.h>

int main() {
    iubpatch::Bytes source{1, 2, 3}, target{1, 4, 3};
    auto encoded = iubpatch::create_patch(source, target);
    if (!encoded) return 1;
    auto once = iubpatch::apply_patch(encoded.value(), source);
    if (!once || once.value() != target) return 4;
    auto patch = iubpatch::load_patch_from_memory(encoded.value());
    if (!patch) return 2;
    auto metadata = patch.value()->get_metadata();
    if (!metadata || metadata->src_size != source.size() || metadata->target_size != target.size()) return 5;
    auto result = patch.value()->apply(source);
    return result && result.value() == target ? 0 : 3;
}
