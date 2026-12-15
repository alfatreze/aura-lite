#pragma once

class Environment
{
public:
    static bool sMockDsiMode;
    static inline bool IsDsiMode() { return sMockDsiMode; }
};
