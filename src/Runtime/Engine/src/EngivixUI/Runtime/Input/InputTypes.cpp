#include "EngivixUI/Runtime/Core/Base/SWidget.h"

namespace Engivix::UI {

    FReply::FReply(const FReply&) = default;
    FReply::FReply(FReply&&) noexcept = default;
    FReply& FReply::operator=(const FReply&) = default;
    FReply& FReply::operator=(FReply&&) noexcept = default;
    FReply::~FReply() = default;

    FReply FReply::Handled() {
        FReply reply;
        reply.isHandled = true;
        return reply;
    }

    FReply FReply::Unhandled() {
        FReply reply;
        reply.isHandled = false;
        return reply;
    }

    FReply& FReply::setFocus(Ref<SWidget> widget) {
        requestFocus = true;
        focusTarget = std::move(widget);
        return *this;
    }

}
