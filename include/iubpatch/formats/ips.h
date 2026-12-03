#pragma once

#include "iubpatch/patch.h"
#include <memory>

namespace iubpatch {

// IPS (International Patching System) format
class IUBPATCH_API IPSPatch : public Patch {
public:
    static Result<std::unique_ptr<IPSPatch>> load(const Bytes& patch_data);

    static Result<std::unique_ptr<IPSPatch>> load_view(std::span<const Byte> data);

    static Result<std::unique_ptr<IPSPatch>> load_from_file(const std::string& path);
    
    ~IPSPatch() override;
    
    Format get_format() const noexcept override {
        return is_ips32() ? Format::IPS32 : Format::IPS;
    }

    Result<PatchMetadata> get_metadata() const override;

    Result<Bytes> apply(const Bytes& source, const PatchOptions& options = {}) const override;
    
    Result<Bytes> apply_view(std::span<const Byte> source, const PatchOptions& options = {}) const override;

    Result<void> apply_to_file(const std::string& source, const std::string& output,
                               const PatchOptions& options = {}) const override;
    Result<void> validate() const override;

    const char* format_name() const noexcept override { return format_to_string(get_format()); }
    
    // True for the four-byte-offset IPS32 variant.
    bool is_ips32() const noexcept;
    
private:
    IPSPatch();
    class Impl;
    std::unique_ptr<Impl> impl_;
};

IUBPATCH_API bool is_ips_format(const Bytes& data);

} // namespace iubpatch
