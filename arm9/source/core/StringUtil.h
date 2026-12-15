#pragma once

class StringUtil
{
public:
    /// @brief Copies the null terminated string in src to the
    ///        dst buffer of size dstSize. If dstSize > 0 the dst
    ///        buffer is guarenteed to be null terminated, even
    ///        if src is truncated to fit in dst.
    /// @param dst The destination buffer.
    /// @param src The source string (null terminated).
    /// @param dstLength The length of the destination buffer in characters.
    static u32 Copy(char* dst, const char* src, u32 dstLength);

    /// @brief Copies the null terminated string in src to the
    ///        dst buffer of size dstSize. If dstSize > 0 the dst
    ///        buffer is guarenteed to be null terminated, even
    ///        if src is truncated to fit in dst.
    /// @param dst The destination buffer.
    /// @param src The source string (null terminated).
    /// @param dstLength The length of the destination buffer in char16_t characters.
    static u32 Copy(char16_t* dst, const char16_t* src, u32 dstLength);

    /// @brief Copies the null terminated string in src to the
    ///        dst buffer of size dstSize. If dstSize > 0 the dst
    ///        buffer is guarenteed to be null terminated, even
    ///        if src is truncated to fit in dst.
    /// @param dst The destination buffer.
    /// @param src The source string (null terminated).
    /// @param dstLength The length of the destination buffer in char16_t characters.
    static u32 Copy(char16_t* dst, const char* src, u32 dstLength);

    /// @brief Strips scene numbers, trailing region/revision tags, and file extension
    ///        for cleaner ROM list presentation without losing fallback identity.
    static u32 CleanRomDisplayName(char* dst, const char* fileName, u32 dstLength);

    /// @brief Extracts up to 4 game-code characters safely without mini_printf %.4s precision issues.
    static u32 CopyGameCode4(char* dst, const char* gameCode, u32 dstLength);
};
