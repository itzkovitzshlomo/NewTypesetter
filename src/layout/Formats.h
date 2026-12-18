#pragma once
#include "document/Document.h"
#include "typography/TextEngine.h"

inline std::vector<ParaFormat> paraFormats(const Document& d, const Story& s) {
    std::vector<ParaFormat> out;
    for (int i = 0; i <= s.text.count('\n'); ++i) {
        const int n = i < int(s.styles.size()) ? s.styles[i] : 0;
        const auto& st = d.styles[n >= 0 && n < int(d.styles.size()) ? n : 0];
        out.push_back({st.sizePt, st.centered});
    }
    return out;
}
