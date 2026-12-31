// core/file_sink.h - 服务端接收学生机文件时的流式落盘（IceFloe / CIM2 共用）
//
// 旧实现把整个文件（最多 256MB）攒在 std::string 里，收满后再拷贝一份写盘，
// 峰值内存翻倍，而且接收线程在整个写盘期间停摆。这里改为：
//   off == 0 时创建 "<目标>.part"，按收到的偏移直接 WriteFile（支持重传回退覆盖），
//   收满 total 后原子改名为目标文件；任何一步失败立即关闭并删除临时文件。
#pragma once
#ifndef CIM_CORE_FILE_SINK_H
#define CIM_CORE_FILE_SINK_H

#include <cstdint>
#include <string>
#include <windows.h>

namespace cim {

class FileSink {
public:
    FileSink() = default;
    ~FileSink() { Abort(); }
    FileSink(const FileSink&) = delete;
    FileSink& operator=(const FileSink&) = delete;

    bool active() const { return f_ != INVALID_HANDLE_VALUE; }
    uint64_t total() const { return total_; }
    uint64_t written() const { return written_; }
    const std::wstring& target() const { return target_; }

    // 开始一次新的接收。文件先写 <target>.part。
    bool Begin(const std::wstring& target, uint64_t total, std::string& err) {
        Abort();
        if (target.empty()) { err = "目标路径为空"; return false; }
        total_ = total;
        target_ = target;
        tmp_ = target + L".part";
        f_ = CreateFileW(tmp_.c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr,
                         CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (f_ == INVALID_HANDLE_VALUE) { err = "无法创建临时文件"; return false; }
        written_ = 0;
        return true;
    }

    // 写入一个数据块。off 必须不超过已写长度（允许回退覆盖 = 对端重传）。
    bool Write(uint64_t off, const char* data, size_t len, std::string& err) {
        if (f_ == INVALID_HANDLE_VALUE) { err = "接收未开始"; return false; }
        if (off > written_) { err = "数据块不连续"; Abort(); return false; }
        if (off < written_) {
            LARGE_INTEGER mv;
            mv.QuadPart = (LONGLONG)off;
            if (!SetFilePointerEx(f_, mv, nullptr, FILE_BEGIN)) { err = "定位失败"; Abort(); return false; }
            written_ = off;
        }
        const char* p = data;
        size_t left = len;
        while (left > 0) {
            DWORD wr = 0;
            DWORD want = (DWORD)(left > 1024u * 1024u ? 1024u * 1024u : left);
            if (!WriteFile(f_, p, want, &wr, nullptr) || wr == 0) { err = "写入失败"; Abort(); return false; }
            p += wr;
            left -= wr;
            written_ += wr;
        }
        if (written_ > total_) { err = "数据超出声明长度"; Abort(); return false; }
        return true;
    }

    // 收满后调用：关闭文件并改名为最终目标。
    bool Finish(std::string& err) {
        if (f_ == INVALID_HANDLE_VALUE) { err = "接收未开始"; return false; }
        CloseHandle(f_);
        f_ = INVALID_HANDLE_VALUE;
        if (!MoveFileExW(tmp_.c_str(), target_.c_str(),
                         MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
            err = "无法保存到目标路径";
            DeleteFileW(tmp_.c_str());
            tmp_.clear();
            return false;
        }
        tmp_.clear();
        return true;
    }

    // 放弃本次接收并删除临时文件。
    void Abort() {
        if (f_ != INVALID_HANDLE_VALUE) {
            CloseHandle(f_);
            f_ = INVALID_HANDLE_VALUE;
        }
        if (!tmp_.empty()) {
            DeleteFileW(tmp_.c_str());
            tmp_.clear();
        }
        written_ = 0;
        target_.clear();
    }

    // 收满（含 0 字节空文件）即视为完成。
    bool complete() const { return f_ != INVALID_HANDLE_VALUE && written_ >= total_; }

private:
    HANDLE f_ = INVALID_HANDLE_VALUE;
    std::wstring tmp_;
    std::wstring target_;
    uint64_t total_ = 0;
    uint64_t written_ = 0;
};

}  // namespace cim

#endif  // CIM_CORE_FILE_SINK_H
