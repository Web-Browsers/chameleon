#include "embed-xul.h"
static int composite_visible_popups(gfxContext* ctx, mozilla::PresShell* ps,
                                    int width, int height, int32_t appPerCss) {
  using namespace mozilla;
  using namespace mozilla::gfx;
  using mozilla::dom::Document;
  nsXULPopupManager* pm = nsXULPopupManager::GetInstance();
  if (!pm) return 0;
  nsTArray<nsMenuPopupFrame*> popups;
  pm->GetVisiblePopups(popups);

  bool sized = false;
  for (auto* pf : popups) {
    if (!pf) continue;
    LayoutDeviceIntRect b = pf->CalcWidgetBounds();
    if (b.width <= 0 || b.height <= 0) {
      pf->SetSize(nsSize(width * appPerCss, height * appPerCss));
      ps->FrameNeedsReflow(pf, mozilla::IntrinsicDirty::FrameAncestorsAndDescendants,
                           NS_FRAME_IS_DIRTY);
      sized = true;
    }
  }
  if (sized) {
    if (Document* d = ps->GetDocument())
      d->FlushPendingNotifications(mozilla::FlushType::Layout);
    popups.Clear();
    pm->GetVisiblePopups(popups);
    for (auto* pf : popups)
      if (pf) pf->SetPopupPosition(false);
    if (Document* d = ps->GetDocument())
      d->FlushPendingNotifications(mozilla::FlushType::Layout);
    popups.Clear();
    pm->GetVisiblePopups(popups);
  }

  int painted = 0;
  for (size_t i = popups.Length(); i-- > 0;) {
    nsMenuPopupFrame* pf = popups[i];
    if (!pf) continue;
    LayoutDeviceIntRect b = pf->CalcWidgetBounds();
    if (b.width <= 0 || b.height <= 0) continue;
    gfxContextMatrixAutoSaveRestore saveMatrix(ctx);
    ctx->SetMatrix(Matrix::Translation((float)b.x, (float)b.y));
    nsRegion dirty(pf->InkOverflowRectRelativeToSelf());
    nsLayoutUtils::PaintFrame(
        ctx, pf, dirty, NS_RGBA(0, 0, 0, 0),
        static_cast<mozilla::nsDisplayListBuilderMode>(0),
        nsLayoutUtils::PaintFrameFlags::SyncDecodeImages);
    painted++;
  }
  return painted;
}

uint8_t* xul_paint(int width, int height) {
  using namespace mozilla;
  using namespace mozilla::gfx;
  using mozilla::dom::Document;
  if (!g_docShell) return nullptr;
  EnsureSize(width, height);
  PresShell* ps = g_docShell->GetPresShell();
  if (!ps) {
    printf("xul_paint: no PresShell\n");
    return nullptr;
  }
  ps->UnsuppressPainting();
  if (Document* doc2 = ps->GetDocument()) {
    doc2->FlushPendingNotifications(mozilla::FlushType::Layout);
  }

  int32_t stride = width * 4;
  uint8_t* buf = (uint8_t*)calloc((size_t)height * stride, 1);
  RefPtr<DrawTarget> dt = Factory::CreateDrawTargetForData(
      BackendType::SKIA, buf, IntSize(width, height), stride,
      SurfaceFormat::B8G8R8A8);
  if (!dt) {
    printf("xul_paint: CreateDrawTargetForData failed\n");
    free(buf);
    return nullptr;
  }
  UniquePtr<gfxContext> ctx = gfxContext::CreateOrNull(dt);
  if (!ctx) {
    free(buf);
    return nullptr;
  }
  int32_t appPerCss = AppUnitsPerCSSPixel();
  nsRect r(0, 0, width * appPerCss, height * appPerCss);
  ps->RenderDocument(r, RenderDocumentFlags::DrawCaret, NS_RGB(255, 255, 255),
                     ctx.get());

  composite_visible_popups(ctx.get(), ps, width, height, appPerCss);
  return buf;
}

void gpu_ensure_active(int width, int height) {
  using namespace mozilla;
  if (!g_docShell) return;
  EnsureSize(width, height);
  PresShell* ps = g_docShell->GetPresShell();
  if (!ps) return;
  ps->SetNeverPainting(false);
  ps->ActivenessMaybeChanged();
  ps->UnsuppressPainting();
  bool resized = false;
  nsPoint offset;
  nsIWidget* widget = nsContentUtils::GetWidget(ps, &offset);
  if (widget) {
    if (!widget->IsVisible()) widget->Show(true);
    LayoutDeviceIntRect b = widget->GetBounds();
    if (b.width != width || b.height != height) {
      widget->Resize(mozilla::DesktopSize((float)width, (float)height), true);
      resized = true;
    }
  }
  static bool kicked = false;
  if (!kicked || resized) {
    kicked = true;
    if (nsIFrame* root = ps->GetRootFrame()) root->SchedulePaint();
  }
}

uint8_t* paint_popup_overlay(int width, int height) {
  using namespace mozilla;
  using namespace mozilla::gfx;
  if (!g_docShell) return nullptr;
  PresShell* ps = g_docShell->GetPresShell();
  if (!ps) return nullptr;
  nsXULPopupManager* pm = nsXULPopupManager::GetInstance();
  if (!pm) return nullptr;
  nsTArray<nsMenuPopupFrame*> popups;
  pm->GetVisiblePopups(popups);
  if (popups.IsEmpty()) return nullptr;

  size_t need = (size_t)width * (size_t)height * 4;
  if (need == 0) return nullptr;
  uint8_t* buf = (uint8_t*)calloc(need, 1);
  if (!buf) return nullptr;

  int32_t stride = width * 4;
  RefPtr<DrawTarget> dt = Factory::CreateDrawTargetForData(
      BackendType::SKIA, buf, IntSize(width, height), stride,
      SurfaceFormat::B8G8R8A8);
  if (!dt) { free(buf); return nullptr; }
  UniquePtr<gfxContext> ctx = gfxContext::CreateOrNull(dt);
  if (!ctx) { free(buf); return nullptr; }
  int n = composite_visible_popups(ctx.get(), ps, width, height,
                                   AppUnitsPerCSSPixel());
  if (n <= 0) { free(buf); return nullptr; }
  return buf;
}

void PumpEvents() {
  NS_ProcessPendingEvents(nullptr, PR_MillisecondsToInterval(30));
  if (g_docShell) {
    if (mozilla::PresShell* ps = g_docShell->GetPresShell()) {
      if (auto* d = ps->GetDocument()) {
        d->FlushPendingNotifications(mozilla::FlushType::Layout);
      }
    }
  }
}
