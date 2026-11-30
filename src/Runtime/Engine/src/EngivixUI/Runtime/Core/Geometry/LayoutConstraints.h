#pragma once

#include <vector>
#include <variant>
#include <algorithm>

namespace Engivix::UI {

// --- Layout Constraints ---
enum class EConstraintType { EQ, GE, LE };
enum class EConstraintAttribute { 
    Left, Right, Top, Bottom, 
    Width, Height, 
    CenterX, CenterY,
    AspectRatio 
};

namespace Layout {
    struct Absolute {
        float value;
        explicit Absolute(float v) : value(v) {}
    };

    struct Relative {
        float multiplier;
        float offset;
        explicit Relative(float mul, float off = 0.0f) : multiplier(mul), offset(off) {}
    };
} 

struct FConstraint {
    EConstraintAttribute targetAttr;
    EConstraintType type = EConstraintType::EQ;
    
    // Use a simplified storage: 
    // If relative: value = multiplier, constant = offset
    // If absolute: value = pixels, constant = 0
    // We keep the bool flag for internal storage simplicity
    bool relativeToParent = false; 
    float value = 0.0f;     
    float constant = 0.0f;
    
    // Constructors for internal use
    static FConstraint Abs(EConstraintAttribute attr, EConstraintType type, float val) {
        return {attr, type, false, val, 0.0f};
    }
    
    static FConstraint Rel(EConstraintAttribute attr, EConstraintType type, float mul, float off) {
        return {attr, type, true, mul, off};
    }
};

struct FLayoutConstraints {
    std::vector<FConstraint> rules;
    
    // --- Width ---
    FLayoutConstraints& width(const Layout::Absolute& val) {
        rules.push_back(FConstraint::Abs(EConstraintAttribute::Width, EConstraintType::EQ, val.value));
        return *this;
    }
    FLayoutConstraints& width(const Layout::Relative& val) {
        rules.push_back(FConstraint::Rel(EConstraintAttribute::Width, EConstraintType::EQ, val.multiplier, val.offset));
        return *this;
    }
    
    // --- Height ---
    FLayoutConstraints& height(const Layout::Absolute& val) {
        rules.push_back(FConstraint::Abs(EConstraintAttribute::Height, EConstraintType::EQ, val.value));
        return *this;
    }
    FLayoutConstraints& height(const Layout::Relative& val) {
        rules.push_back(FConstraint::Rel(EConstraintAttribute::Height, EConstraintType::EQ, val.multiplier, val.offset));
        return *this;
    }
    
    // --- Left ---
    FLayoutConstraints& left(const Layout::Absolute& val) {
        rules.push_back(FConstraint::Abs(EConstraintAttribute::Left, EConstraintType::EQ, val.value));
        return *this;
    }
    FLayoutConstraints& left(const Layout::Relative& val) {
        rules.push_back(FConstraint::Rel(EConstraintAttribute::Left, EConstraintType::EQ, val.multiplier, val.offset));
        return *this;
    }
    
    // --- Top ---
    FLayoutConstraints& top(const Layout::Absolute& val) {
        rules.push_back(FConstraint::Abs(EConstraintAttribute::Top, EConstraintType::EQ, val.value));
        return *this;
    }
    FLayoutConstraints& top(const Layout::Relative& val) {
        rules.push_back(FConstraint::Rel(EConstraintAttribute::Top, EConstraintType::EQ, val.multiplier, val.offset));
        return *this;
    }

    // --- Right ---
    FLayoutConstraints& right(const Layout::Absolute& val) {
        rules.push_back(FConstraint::Abs(EConstraintAttribute::Right, EConstraintType::EQ, val.value));
        return *this;
    }
    FLayoutConstraints& right(const Layout::Relative& val) {
        rules.push_back(FConstraint::Rel(EConstraintAttribute::Right, EConstraintType::EQ, val.multiplier, val.offset));
        return *this;
    }

    // --- Bottom ---
    FLayoutConstraints& bottom(const Layout::Absolute& val) {
        rules.push_back(FConstraint::Abs(EConstraintAttribute::Bottom, EConstraintType::EQ, val.value));
        return *this;
    }
    FLayoutConstraints& bottom(const Layout::Relative& val) {
        rules.push_back(FConstraint::Rel(EConstraintAttribute::Bottom, EConstraintType::EQ, val.multiplier, val.offset));
        return *this;
    }

    // --- Helpers ---
    FLayoutConstraints& center(float offsetX = 0, float offsetY = 0) {
        rules.push_back(FConstraint::Rel(EConstraintAttribute::CenterX, EConstraintType::EQ, 0.5f, offsetX));
        rules.push_back(FConstraint::Rel(EConstraintAttribute::CenterY, EConstraintType::EQ, 0.5f, offsetY));
        return *this;
    }

    FLayoutConstraints& aspectRatio(float ratio) {
        rules.push_back(FConstraint::Abs(EConstraintAttribute::AspectRatio, EConstraintType::EQ, ratio));
        return *this;
    }

    // Generic rule management
    void addRule(EConstraintAttribute attr, EConstraintType type, float val, bool relative = false, float offset = 0.0f) {
        removeRulesForAttribute(attr);
        if (relative) {
            rules.push_back(FConstraint::Rel(attr, type, val, offset));
        } else {
            rules.push_back(FConstraint::Abs(attr, type, val));
        }
    }

    void removeRulesForAttribute(EConstraintAttribute attr) {
        auto it = std::remove_if(rules.begin(), rules.end(), [attr](const FConstraint& c) {
            return c.targetAttr == attr;
        });
        rules.erase(it, rules.end());
    }
}; 

} // namespace Engivix::UI
