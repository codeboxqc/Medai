#include "ui/ChatWidget.hpp"
#include "ui/DrawPrimitives.hpp"
#include <algorithm>
#include <cmath>

namespace medai {

namespace {

std::vector<std::pair<size_t, size_t>> splitParagraphRanges(const std::string& text) {
    std::vector<std::pair<size_t, size_t>> out;
    size_t start = 0;
    while (start <= text.size()) {
        size_t sep = text.find("\n\n", start);
        if (sep == std::string::npos) {
            if (start < text.size()) out.emplace_back(start, text.size());
            break;
        }
        if (sep > start) out.emplace_back(start, sep);
        start = sep + 2;
    }
    if (out.empty() && !text.empty()) {
        out.emplace_back(0, text.size());
    }
    return out;
}

} // namespace

void ChatWidget::setDomainLabels(const std::string& userTag, const std::string& aiTag,
                                 const std::string& emptyTitle, bool showMedicalDisclaimer) {
    userTag_ = userTag;
    aiTag_ = aiTag;
    emptyTitle_ = emptyTitle;
    showMedicalDisclaimer_ = showMedicalDisclaimer;
}

void ChatWidget::setMessages(std::vector<ChatMessage> msgs) {
    for (auto& m : msgs) {
        m.text = sanitizeDisplayText(m.text);
    }
    messages_ = std::move(msgs);
    msgVersions_.assign(messages_.size(), 1);
    layoutCache_.assign(messages_.size(), CachedLayout{});
    selMsgIdx_ = -1;
    selAnchorByte_ = selCaretByte_ = 0;
    stickToBottom_ = true;
}

void ChatWidget::appendMessage(ChatMessage msg) {
    msg.text = sanitizeDisplayText(msg.text);
    messages_.push_back(std::move(msg));
    msgVersions_.push_back(1);
    layoutCache_.emplace_back();
    stickToBottom_ = true;
}

void ChatWidget::appendTokenToLast(const std::string& chunk) {
    if (messages_.empty() || chunk.empty()) return;
    messages_.back().text += sanitizeDisplayText(chunk);
    if (msgVersions_.size() < messages_.size()) {
        msgVersions_.resize(messages_.size(), 1);
        layoutCache_.resize(messages_.size());
    }
    ++msgVersions_.back();
}

void ChatWidget::finishStreamingLast() {
    if (!messages_.empty()) {
        messages_.back().streaming = false;
    }
}

void ChatWidget::clearMessages() {
    messages_.clear();
    msgVersions_.clear();
    layoutCache_.clear();
    lineHits_.clear();
    paraHits_.clear();
    msgHits_.clear();
    scrollY_ = 0.0f;
    maxScroll_ = 0.0f;
    selMsgIdx_ = -1;
}

void ChatWidget::scrollToBottom() {
    stickToBottom_ = true;
    scrollY_ = maxScroll_;
}

bool ChatWidget::hasSelection() const {
    return selMsgIdx_ >= 0 && selMsgIdx_ < static_cast<int>(messages_.size()) &&
           selAnchorByte_ != selCaretByte_;
}

std::string ChatWidget::selectedText() const {
    if (!hasSelection()) return {};
    const std::string& txt = messages_[selMsgIdx_].text;
    size_t a = std::min(selAnchorByte_, selCaretByte_);
    size_t b = std::max(selAnchorByte_, selCaretByte_);
    a = std::min(a, txt.size());
    b = std::min(b, txt.size());
    return txt.substr(a, b - a);
}

bool ChatWidget::hitTestMessageByte(float x, float y, SystemFontManager& fonts, int& outMsg, size_t& outByte) {
    for (const auto& lh : lineHits_) {
        if (y >= lh.rect.y && y <= lh.rect.y + lh.rect.h && lh.textPtr) {
            outMsg = lh.msgIdx;
            size_t local = fonts.hitTestCharOffset(FontRole::Body, *lh.textPtr, x - lh.rect.x);
            outByte = lh.startByte + local;
            return true;
        }
    }
    return false;
}

bool ChatWidget::isHoveringInteractive(float mx, float my) const {
    for (const auto& m : msgHits_) {
        if (draw::pointInRect(mx, my, m.copyBtn) || draw::pointInRect(mx, my, m.regenBtn)) return true;
    }
    for (const auto& p : paraHits_) {
        if (draw::pointInRect(mx, my, p.copyBtn)) return true;
    }
    return false;
}

ChatAction ChatWidget::handleEvent(const SDL_Event& ev, const SDL_FRect& bounds,
                                   SystemFontManager& fonts, float scale) {
    ChatAction act;

    if (ev.type == SDL_EVENT_MOUSE_WHEEL && draw::pointInRect(ev.wheel.mouse_x, ev.wheel.mouse_y, bounds)) {
        scrollY_ -= ev.wheel.y * 44.0f * scale;
        scrollY_ = std::clamp(scrollY_, 0.0f, maxScroll_);
        stickToBottom_ = (maxScroll_ - scrollY_ < 18.0f * scale);
        return act;
    }

    if (ev.type == SDL_EVENT_MOUSE_MOTION) {
        lastMouseX_ = ev.motion.x;
        lastMouseY_ = ev.motion.y;
        if (draggingScrollbar_ && trackRect_.h > thumbRect_.h) {
            float usable = trackRect_.h - thumbRect_.h;
            float rel = std::clamp(ev.motion.y - trackRect_.y - scrollDragOffset_, 0.0f, usable);
            scrollY_ = (rel / usable) * maxScroll_;
            stickToBottom_ = (maxScroll_ - scrollY_ < 18.0f * scale);
        } else if (selectingText_ && selMsgIdx_ >= 0) {
            int msg = -1;
            size_t bytePos = 0;
            if (hitTestMessageByte(ev.motion.x, ev.motion.y, fonts, msg, bytePos) && msg == selMsgIdx_) {
                selCaretByte_ = bytePos;
            }
        }
        return act;
    }

    if (ev.type == SDL_EVENT_MOUSE_BUTTON_DOWN && ev.button.button == SDL_BUTTON_RIGHT) {
        float mx = ev.button.x, my = ev.button.y;
        if (draw::pointInRect(mx, my, bounds)) {
            if (hasSelection()) {
                act.type = ChatAction::Type::CopySelection;
                act.messageIndex = selMsgIdx_;
                act.payload = selectedText();
                return act;
            }
            int msg = -1;
            size_t bytePos = 0;
            if (hitTestMessageByte(mx, my, fonts, msg, bytePos) && msg >= 0 && msg < static_cast<int>(messages_.size())) {
                act.type = ChatAction::Type::CopyFullMessage;
                act.messageIndex = msg;
                act.payload = messages_[msg].text;
                return act;
            }
        }
        return act;
    }

    if (ev.type == SDL_EVENT_MOUSE_BUTTON_DOWN && ev.button.button == SDL_BUTTON_LEFT) {
        float mx = ev.button.x, my = ev.button.y;
        if (!draw::pointInRect(mx, my, bounds)) {
            selectingText_ = false;
            return act;
        }

        if (maxScroll_ > 0.0f && draw::pointInRect(mx, my, thumbRect_)) {
            draggingScrollbar_ = true;
            scrollDragOffset_ = my - thumbRect_.y;
            return act;
        }

        for (const auto& mb : msgHits_) {
            if (draw::pointInRect(mx, my, mb.copyBtn)) {
                act.type = ChatAction::Type::CopyFullMessage;
                act.messageIndex = mb.msgIdx;
                act.payload = messages_[mb.msgIdx].text;
                return act;
            }
            if (mb.regenBtn.w > 0.0f && draw::pointInRect(mx, my, mb.regenBtn)) {
                act.type = ChatAction::Type::RegenerateFromMessage;
                act.messageIndex = mb.msgIdx;
                return act;
            }
        }

        for (const auto& pb : paraHits_) {
            if (draw::pointInRect(mx, my, pb.copyBtn) && pb.msgIdx >= 0 && pb.msgIdx < static_cast<int>(messages_.size())) {
                const auto& mtxt = messages_[pb.msgIdx].text;
                size_t ps = std::min(pb.startByte, mtxt.size());
                size_t pe = std::min(pb.endByte, mtxt.size());
                act.type = ChatAction::Type::CopyParagraph;
                act.messageIndex = pb.msgIdx;
                act.payload = mtxt.substr(ps, pe - ps);
                return act;
            }
        }

        int msg = -1;
        size_t bytePos = 0;
        if (hitTestMessageByte(mx, my, fonts, msg, bytePos)) {
            selectingText_ = true;
            selMsgIdx_ = msg;
            selAnchorByte_ = bytePos;
            selCaretByte_ = bytePos;
        } else {
            selMsgIdx_ = -1;
            selAnchorByte_ = selCaretByte_ = 0;
        }
    }

    if (ev.type == SDL_EVENT_MOUSE_BUTTON_UP && ev.button.button == SDL_BUTTON_LEFT) {
        draggingScrollbar_ = false;
        selectingText_ = false;
    }

    return act;
}

void ChatWidget::render(SDL_Renderer* r, const SDL_FRect& bounds,
                        const ThemePalette& theme, SystemFontManager& fonts, float scale) {
    lineHits_.clear();
    paraHits_.clear();
    msgHits_.clear();

    draw::fillRoundedRect(r, bounds, 16.0f * scale, theme.bgSecondary);
    draw::strokeRoundedRect(r, bounds, 16.0f * scale, 1.0f, theme.border);

    SDL_Rect clip{
        static_cast<int>(bounds.x + 2.0f),
        static_cast<int>(bounds.y + 2.0f),
        std::max(1, static_cast<int>(bounds.w - 4.0f)),
        std::max(1, static_cast<int>(bounds.h - 4.0f))
    };
    SDL_SetRenderClipRect(r, &clip);

    const float pad = 18.0f * scale;
    const float scrollbarW = 8.0f * scale;
    const float contentW = std::max(160.0f, bounds.w - pad * 2.0f - scrollbarW - 6.0f * scale);
    const float lineH = fonts.lineHeight(FontRole::Body);
    const float smallH = fonts.lineHeight(FontRole::Small);

    if (messages_.empty()) {
        const std::string& headline = emptyTitle_;
        const std::string sub = "Ask a question below or click File to analyze a document locally.";
        float hw = 0.0f, hh = 0.0f;
        fonts.measureText(FontRole::Heading, headline, hw, hh);
        fonts.drawText(FontRole::Heading, headline,
                       bounds.x + (bounds.w - hw) * 0.5f,
                       bounds.y + bounds.h * 0.40f,
                       theme.textPrimary);

        auto subLines = fonts.wrapText(FontRole::Body, sub, std::min(contentW, 480.0f * scale));
        float sy = bounds.y + bounds.h * 0.40f + hh + 12.0f * scale;
        for (const auto& sl : subLines) {
            float lw = 0.0f, lh = 0.0f;
            fonts.measureText(FontRole::Body, sl.text, lw, lh);
            fonts.drawText(FontRole::Body, sl.text, bounds.x + (bounds.w - lw) * 0.5f, sy, theme.textSecondary);
            sy += lineH;
        }
        SDL_SetRenderClipRect(r, nullptr);
        return;
    }

    if (layoutCache_.size() != messages_.size()) {
        layoutCache_.resize(messages_.size());
        msgVersions_.resize(messages_.size(), 1);
    }

    // Pass 1: update only dirty message layouts (O(1) on unchanged frames!)
    float totalH = pad;
    for (size_t i = 0; i < messages_.size(); ++i) {
        const auto& m = messages_[i];
        auto& pm = layoutCache_[i];
        const uint64_t ver = msgVersions_[i];

        if (pm.version != ver || std::abs(pm.cachedContentW - contentW) > 0.5f || std::abs(pm.cachedScale - scale) > 0.01f) {
            pm.version = ver;
            pm.cachedContentW = contentW;
            pm.cachedScale = scale;
            pm.paraLines.clear();

            pm.bubbleW = m.isUser ? std::min(contentW * 0.80f, 640.0f * scale) : contentW;
            float rightReserve = m.isUser ? 32.0f * scale : 56.0f * scale;
            float textW = std::max(60.0f, pm.bubbleW - rightReserve);

            pm.paraRanges = splitParagraphRanges(m.text);
            float textTotalH = 0.0f;
            if (pm.paraRanges.empty()) {
                textTotalH = lineH;
            } else {
                pm.paraLines.reserve(pm.paraRanges.size());
                for (size_t p = 0; p < pm.paraRanges.size(); ++p) {
                    auto [ps, pe] = pm.paraRanges[p];
                    auto lines = fonts.wrapText(FontRole::Body, m.text.substr(ps, pe - ps), textW);
                    for (auto& ln : lines) {
                        ln.startByte += ps;
                        ln.endByte += ps;
                    }
                    textTotalH += static_cast<float>(lines.size()) * lineH;
                    if (p + 1 < pm.paraRanges.size()) textTotalH += 10.0f * scale;
                    pm.paraLines.push_back(std::move(lines));
                }
            }

            float headerH = 32.0f * scale;
            float footerH = m.isUser ? 14.0f * scale : 34.0f * scale;
            pm.bubbleH = headerH + textTotalH + footerH;
        }
        totalH += pm.bubbleH + 14.0f * scale;
    }

    maxScroll_ = std::max(0.0f, totalH - bounds.h);
    if (stickToBottom_) {
        scrollY_ = maxScroll_;
    } else {
        scrollY_ = std::clamp(scrollY_, 0.0f, maxScroll_);
    }

    // Pass 2: render ONLY visible messages within viewport clip
    float curY = bounds.y + pad - scrollY_;
    size_t selA = hasSelection() ? std::min(selAnchorByte_, selCaretByte_) : 0;
    size_t selB = hasSelection() ? std::max(selAnchorByte_, selCaretByte_) : 0;

    for (size_t i = 0; i < messages_.size(); ++i) {
        const auto& m = messages_[i];
        const auto& pm = layoutCache_[i];
        float bx = m.isUser ? (bounds.x + bounds.w - pad - scrollbarW - 6.0f * scale - pm.bubbleW)
                            : (bounds.x + pad);
        SDL_FRect card{bx, curY, pm.bubbleW, pm.bubbleH};

        if (card.y + card.h >= bounds.y && card.y <= bounds.y + bounds.h) {
            SDL_Color bg = m.isUser ? theme.bgUserBubble : theme.bgAiBubble;
            SDL_Color br = m.isUser ? withAlpha(theme.accent, 110) : theme.border;
            draw::fillRoundedRect(r, card, 14.0f * scale, bg);
            draw::strokeRoundedRect(r, card, 14.0f * scale, 1.0f, br);

            if (!m.isUser) {
                draw::fillRoundedRect(r, {card.x + 2.0f, card.y + 12.0f * scale, 3.0f * scale, card.h - 24.0f * scale},
                                      1.5f * scale, theme.accent);
            }

            const std::string& tag = m.isUser ? userTag_ : aiTag_;
            SDL_Color tagCol = m.isUser ? theme.textMuted : theme.accent;
            fonts.drawText(FontRole::Small, tag, card.x + 16.0f * scale, card.y + 9.0f * scale, tagCol);

            MessageButtonHitbox mb;
            mb.msgIdx = static_cast<int>(i);

            float btnH = 20.0f * scale;
            float copyW = 54.0f * scale;
            mb.copyBtn = {card.x + card.w - copyW - 12.0f * scale, card.y + 6.0f * scale, copyW, btnH};
            bool hoverCopy = draw::pointInRect(lastMouseX_, lastMouseY_, mb.copyBtn);
            draw::fillRoundedRect(r, mb.copyBtn, 6.0f * scale, hoverCopy ? theme.bgHover : theme.bgCard);
            fonts.drawText(FontRole::Small, "Copy", mb.copyBtn.x + 11.0f * scale, mb.copyBtn.y + 3.0f * scale, theme.textSecondary);

            if (!m.isUser && !m.streaming) {
                float regenW = 84.0f * scale;
                mb.regenBtn = {mb.copyBtn.x - regenW - 6.0f * scale, mb.copyBtn.y, regenW, btnH};
                bool hoverRegen = draw::pointInRect(lastMouseX_, lastMouseY_, mb.regenBtn);
                draw::fillRoundedRect(r, mb.regenBtn, 6.0f * scale, hoverRegen ? theme.bgHover : theme.bgCard);
                fonts.drawText(FontRole::Small, "Regenerate", mb.regenBtn.x + 8.0f * scale, mb.regenBtn.y + 3.0f * scale, theme.textSecondary);
            }
            msgHits_.push_back(mb);

            float ty = card.y + 32.0f * scale;
            float tx = card.x + 16.0f * scale;
            for (size_t p = 0; p < pm.paraLines.size(); ++p) {
                const auto& lines = pm.paraLines[p];
                float paraTop = ty;

                if (!m.isUser && pm.paraRanges.size() > 1 && p < pm.paraRanges.size()) {
                    auto [ps, pe] = pm.paraRanges[p];
                    SDL_FRect pbtn{card.x + card.w - 30.0f * scale, paraTop, 20.0f * scale, 18.0f * scale};
                    bool pHover = draw::pointInRect(lastMouseX_, lastMouseY_, pbtn);
                    draw::fillRoundedRect(r, pbtn, 5.0f * scale, pHover ? theme.bgHover : withAlpha(theme.bgCard, 180));
                    fonts.drawText(FontRole::Small, "P", pbtn.x + 6.0f * scale, pbtn.y + 1.0f * scale, theme.textMuted);
                    paraHits_.push_back({static_cast<int>(i), ps, pe, pbtn});
                }

                for (const auto& ln : lines) {
                    if (ty + lineH >= bounds.y && ty <= bounds.y + bounds.h) {
                        if (hasSelection() && selMsgIdx_ == static_cast<int>(i)) {
                            size_t ovA = std::max(selA, ln.startByte);
                            size_t ovB = std::min(selB, ln.endByte);
                            if (ovB > ovA && !ln.text.empty()) {
                                float x0 = 0.0f, x1 = 0.0f, dummyH = 0.0f;
                                size_t relA = std::min(ovA - ln.startByte, ln.text.size());
                                size_t relB = std::min(ovB - ln.startByte, ln.text.size());
                                fonts.measureSlice(FontRole::Body, ln.text.data(), relA, x0, dummyH);
                                fonts.measureSlice(FontRole::Body, ln.text.data(), relB, x1, dummyH);
                                draw::fillRoundedRect(r, {tx + x0, ty, std::max(4.0f, x1 - x0), lineH}, 3.0f, theme.selectionBg);
                            }
                        }

                        fonts.drawText(FontRole::Body, ln.text, tx, ty, theme.textPrimary);
                        lineHits_.push_back({static_cast<int>(i), ln.startByte, ln.endByte, &ln.text,
                                             {tx, ty, pm.bubbleW - 50.0f * scale, lineH}});
                    }
                    ty += lineH;
                }
                if (p + 1 < pm.paraLines.size()) ty += 10.0f * scale;
            }

            if (!m.isUser) {
                float footY = card.y + card.h - 24.0f * scale;
                const char* pillLabel = showMedicalDisclaimer_ ? "Educational Info Only" : "Local AI Specialist";
                SDL_FRect pill{card.x + 16.0f * scale, footY - 1.0f * scale, 134.0f * scale, smallH + 4.0f * scale};
                draw::fillRoundedRect(r, pill, 6.0f * scale, theme.accentSoft);
                fonts.drawText(FontRole::Small, pillLabel, pill.x + 7.0f * scale, pill.y + 2.0f * scale, theme.accent);

                std::string rightMeta = m.streaming
                    ? "Generating locally..."
                    : (showMedicalDisclaimer_
                        ? (m.modelName.empty() ? "Not a clinical diagnosis" : m.modelName + " · Not a clinical diagnosis")
                        : (m.modelName.empty() ? "100% Offline Inference" : m.modelName + " · Offline"));
                fonts.drawText(FontRole::Small, rightMeta, pill.x + pill.w + 10.0f * scale, footY + 1.0f * scale, theme.textMuted);
            }
        }

        curY += pm.bubbleH + 14.0f * scale;
    }

    if (maxScroll_ > 0.0f) {
        trackRect_ = {bounds.x + bounds.w - scrollbarW - 4.0f * scale, bounds.y + 10.0f * scale,
                      scrollbarW, bounds.h - 20.0f * scale};
        draw::fillRoundedRect(r, trackRect_, scrollbarW * 0.5f, withAlpha(theme.border, 90));
        float ratio = bounds.h / (bounds.h + maxScroll_);
        float thumbH = std::max(28.0f * scale, trackRect_.h * ratio);
        float thumbY = trackRect_.y + (scrollY_ / maxScroll_) * (trackRect_.h - thumbH);
        thumbRect_ = {trackRect_.x, thumbY, scrollbarW, thumbH};
        draw::fillRoundedRect(r, thumbRect_, scrollbarW * 0.5f,
                              draggingScrollbar_ ? theme.accent : theme.borderStrong);
    } else {
        trackRect_ = {};
        thumbRect_ = {};
    }

    SDL_SetRenderClipRect(r, nullptr);
}

} // namespace medai
