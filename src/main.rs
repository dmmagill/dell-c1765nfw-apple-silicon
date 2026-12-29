use eframe::egui::{self, Color32, RichText, Vec2};
use std::{env, path::PathBuf, time::Duration};

#[derive(Clone, Copy, PartialEq)] enum ColorMode { Rgb, Gray }
#[derive(Clone, Copy, PartialEq)] enum Duplex { None, LongEdge, ShortEdge }
impl Duplex {
    fn label(self) -> &'static str { match self { Self::None => "One-sided", Self::LongEdge => "Two-sided · long edge", Self::ShortEdge => "Two-sided · short edge" } }
    fn pjl(self) -> &'static str { match self { Self::None => "OFF", Self::LongEdge => "LONGEDGE", Self::ShortEdge => "SHORTEDGE" } }
}
struct SetupApp { copies: u32, color: ColorMode, duplex: Duplex, media: String, status: String, preview: String, scanner_status: String, dark_mode: bool, screenshot: Option<PathBuf>, frames: u32 }
impl SetupApp {
    fn new(screenshot: Option<PathBuf>) -> Self {
        let scanner_status = scanner_architecture_status();
        Self { copies: 1, color: ColorMode::Rgb, duplex: Duplex::None, media: "Plain".into(), status: "A4 · 600 dpi · RGB — verified C1765 defaults".into(), preview: String::new(), scanner_status, dark_mode: false, screenshot, frames: 0 }
    }
    fn prepare(&mut self) {
        let blocked = ["Label", "Envelope", "Plain-side2", "PlainThick-side2", "Covers-side2", "Coated-side2", "Recycled-side2"];
        if self.duplex != Duplex::None && blocked.contains(&self.media.as_str()) { self.status = format!("{} cannot be used with two-sided printing.", self.media); self.preview.clear(); return; }
        let render = match self.color { ColorMode::Rgb => "COLOR", ColorMode::Gray => "GRAYSCALE" };
        self.preview = format!("@PJL SET DUPLEX={}\r\n@PJL SET MEDIASOURCE=0\r\n@PJL SET RENDERMODE={}\r\n@PJL SET RESOLUTION=600\r\n@PJL SET BITSPERPIXEL=2\r\n@PJL SET COPIES={}\r\n", self.duplex.pjl(), render, self.copies);
        self.status = "Prepared the original filter’s PJL setup sequence.".into();
    }
    fn screenshot(&mut self, ctx: &egui::Context) {
        if self.frames == 120 { ctx.send_viewport_cmd(egui::ViewportCommand::Screenshot); }
        for event in ctx.input(|i| i.events.clone()) { if let egui::Event::Screenshot { image, .. } = event { if let Some(path) = self.screenshot.take() { let rgba: Vec<u8> = image.pixels.iter().flat_map(|p| [p.r(), p.g(), p.b(), p.a()]).collect(); if let Some(buffer) = image::RgbaImage::from_raw(image.size[0] as u32, image.size[1] as u32, rgba) { let _ = buffer.save(path); } ctx.send_viewport_cmd(egui::ViewportCommand::Close); } } }
    }
}

fn scanner_architecture_status() -> String {
    "The Apple Silicon module reconstructs the original ICA callback lifecycle and Dell TCP scan protocol. Live hardware validation is still required for the connected scanner.".into()
}
impl eframe::App for SetupApp {
    fn update(&mut self, ctx: &egui::Context, _: &mut eframe::Frame) {
        self.frames += 1; self.screenshot(ctx); if self.screenshot.is_some() { ctx.request_repaint_after(Duration::from_millis(16)); }
        ctx.set_visuals(if self.dark_mode { egui::Visuals::dark() } else { egui::Visuals::light() });
        let (canvas, card, title, muted) = if self.dark_mode { (Color32::from_rgb(20, 24, 31), Color32::from_rgb(35, 42, 53), Color32::from_rgb(239, 244, 250), Color32::from_rgb(177, 190, 205)) } else { (Color32::from_rgb(247,249,252), Color32::WHITE, Color32::from_rgb(30,39,54), Color32::from_gray(90)) };
        egui::CentralPanel::default().frame(egui::Frame::none().fill(canvas)).show(ctx, |ui| {
            ui.add_space(24.0); ui.horizontal(|ui| { ui.add_space(34.0); ui.vertical(|ui| { ui.label(RichText::new("APPLE SILICON DELL C1765NFW").size(13.0).color(Color32::from_rgb(45,140,230)).strong()); ui.label(RichText::new("Print Settings").size(30.0).color(title).strong()); ui.label(RichText::new("Apple Silicon reconstruction of verified legacy print settings").size(15.0).color(muted)); }); ui.with_layout(egui::Layout::right_to_left(egui::Align::Center), |ui| { ui.add_space(34.0); if ui.button(if self.dark_mode { "☀ Light mode" } else { "☾ Dark mode" }).clicked() { self.dark_mode = !self.dark_mode; } }); });
            ui.add_space(16.0); egui::Frame::group(ui.style()).fill(card).inner_margin(egui::Margin::same(16.0)).show(ui, |ui| { ui.set_width((ui.available_width()-68.0).max(520.0)); ui.label(RichText::new("Driver capability").strong().color(title)); ui.label(RichText::new("Print settings are reconstructed for Apple Silicon.").color(Color32::from_rgb(45, 140, 230))); ui.label(RichText::new(&self.scanner_status).size(12.0).color(muted)); });
            ui.add_space(12.0); egui::Frame::group(ui.style()).fill(card).inner_margin(egui::Margin::same(16.0)).show(ui, |ui| {
                ui.set_width((ui.available_width()-68.0).max(520.0)); ui.label(RichText::new("Scanner validation").strong().color(title));
                ui.label(RichText::new("The module now follows the recovered original lifecycle: ICA setup, Dell scanner lock, scan-info setup, RGB frame delivery, and completion notification. Test it against the connected scanner and retain the driver log or USB/network traffic capture for any failure.").size(12.0).color(muted));
                ui.add_space(5.0); ui.label(RichText::new("For validation, record connection type (USB or network, plus IP if applicable), macOS and scanner firmware versions, scan settings, and the resulting image.").size(12.0).color(muted));
            });
            ui.add_space(12.0); egui::Frame::group(ui.style()).fill(card).inner_margin(egui::Margin::same(16.0)).show(ui, |ui| { ui.set_width((ui.available_width()-68.0).max(520.0)); ui.label(RichText::new("Where is the installer?").strong().color(title)); ui.label(RichText::new("Find Dell C1765 Apple Silicon Debug Installer.pkg in this project’s dist folder.").strong().color(Color32::from_rgb(45, 140, 230))); ui.label(RichText::new("It installs only the separate Apple Silicon debug scanner module and leaves the official Dell driver untouched.").size(12.0).color(muted)); if ui.button("Show installer name").clicked() { self.status = "Installer: Dell C1765 Apple Silicon Debug Installer.pkg — located in the dist folder.".into(); } });
            ui.add_space(12.0); egui::Frame::group(ui.style()).fill(card).inner_margin(egui::Margin::same(16.0)).show(ui, |ui| { ui.set_width((ui.available_width()-68.0).max(520.0)); ui.label(RichText::new("Driver profiles").strong().color(title)); ui.label(RichText::new("C1765nf and C1765nfw — Print and Fax").strong().color(Color32::from_rgb(45, 140, 230))); ui.label(RichText::new("All four installed PPD definitions are included as reference resources. Print defaults: A4, 600 dpi, RGB. Fax defaults: A4, 203 × 98 dpi (up to 406 × 392 dpi).").size(12.0).color(muted)); if ui.button("Show exact print PPD name").clicked() { self.status = "Print PPD: Dell C1765nfw Color MFP.".into(); } });
            ui.add_space(12.0); egui::Frame::group(ui.style()).fill(card).inner_margin(egui::Margin::same(18.0)).show(ui, |ui| {
                ui.set_width((ui.available_width()-68.0).max(520.0)); ui.heading("Job setup"); ui.add_space(8.0);
                ui.horizontal(|ui| { ui.label("Paper"); ui.label(RichText::new("A4 (595 × 842 pt)").strong()); ui.separator(); ui.label("Quality"); ui.label(RichText::new("600 dpi").strong()); });
                ui.add_space(8.0); ui.label("Output color"); ui.horizontal(|ui| { ui.selectable_value(&mut self.color, ColorMode::Rgb, "Color (RGB)"); ui.selectable_value(&mut self.color, ColorMode::Gray, "Black (grayscale)"); });
                ui.add_space(6.0); ui.label("Two-sided printing"); ui.horizontal(|ui| { for mode in [Duplex::None, Duplex::LongEdge, Duplex::ShortEdge] { ui.selectable_value(&mut self.duplex, mode, mode.label()); } });
                ui.add_space(6.0); ui.horizontal(|ui| { ui.label("Copies"); ui.add(egui::DragValue::new(&mut self.copies).range(1..=999)); ui.label("Media"); egui::ComboBox::from_id_salt("media").selected_text(&self.media).show_ui(ui, |ui| { for m in ["Plain", "PlainThick", "Recycled", "Label", "Envelope", "Plain-side2"] { ui.selectable_value(&mut self.media, m.to_owned(), m); } }); });
                ui.add_space(10.0); if ui.add_sized(Vec2::new(200.0,30.0), egui::Button::new(RichText::new("Prepare job settings").strong())).clicked() { self.prepare(); } ui.add_space(6.0); ui.label(RichText::new(&self.status).color(Color32::from_rgb(45,140,230))); if !self.preview.is_empty() { ui.add_space(6.0); ui.monospace(&self.preview); }
            });
            ui.add_space(10.0); ui.horizontal(|ui| { ui.add_space(38.0); ui.label(RichText::new("A live scan capture is the remaining validation step for the reconstructed driver.").size(12.0).color(muted)); });
        });
    }
}
fn main() -> eframe::Result<()> {
    let args: Vec<String> = env::args().collect(); let screenshot = args.iter().position(|a| a == "--screenshot").and_then(|i| args.get(i+1)).map(PathBuf::from);
    let viewport = egui::ViewportBuilder::default().with_inner_size([760.0,650.0]).with_min_inner_size([650.0,520.0]).with_title("Apple Silicon Dell c1765nfw").with_active(screenshot.is_none());
    eframe::run_native("Apple Silicon Dell c1765nfw", eframe::NativeOptions { viewport, ..Default::default() }, Box::new(|_| Ok(Box::new(SetupApp::new(screenshot)))))
}
