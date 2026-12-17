use std::collections::{HashMap, HashSet};
use std::ffi::{c_char, c_void};

use servo::accesskit::{
    Action, ActionRequest, Affine, Node, NodeId, Rect, Role, TreeId, TreeUpdate,
};

#[repr(u8)]
enum SnapshotRole {
    Group,
    Label,
    Separator,
    List,
    Document,
    Heading,
    Link,
}

#[repr(C)]
pub struct SnapshotNode {
    id: u64,
    parent: usize,
    role: SnapshotRole,
    focused: bool,
    focusable: bool,
    disabled: bool,
    clickable: bool,
    name: *const c_char,
    name_length: usize,
    x: f32,
    y: f32,
    width: f32,
    height: f32,
}

#[derive(Default)]
struct Document {
    root: Option<NodeId>,
    focus: Option<NodeId>,
    nodes: HashMap<NodeId, (Node, u64)>,
}

#[derive(Default)]
pub struct Accessibility {
    document_id: Option<TreeId>,
    document: Document,
    viewport_bounds: Rect,
    viewport_transform: Affine,
    click_targets: HashMap<u64, NodeId>,
    pub dirty: bool,
}

impl Accessibility {
    pub fn update(&mut self, view_id: TreeId, update: TreeUpdate) {
        if update.tree_id == view_id {
            self.update_viewport(update);
        } else if Some(update.tree_id) == self.document_id {
            if let Some(tree) = update.tree {
                self.document.root = Some(tree.root);
            }
            self.document.focus = Some(update.focus);
            for (id, node) in update.nodes {
                self.document.nodes.entry(id).or_default().0 = node;
            }
            self.dirty = true;
        }
    }

    fn update_viewport(&mut self, update: TreeUpdate) {
        // Servo sends the viewport and document graft together, followed by a focus-only update.
        let Some(tree) = update.tree else {
            return;
        };
        let Some((_, viewport)) = update.nodes.iter().find(|(id, _)| *id == tree.root) else {
            return;
        };
        let document_id = update
            .nodes
            .iter()
            .filter(|(id, _)| viewport.children().contains(id))
            .find_map(|(_, node)| node.tree_id());
        if self.document_id != document_id {
            self.document_id = document_id;
            self.document = Document::default();
            self.click_targets.clear();
        }
        self.viewport_bounds = viewport.bounds().unwrap_or_default();
        self.viewport_transform = viewport.transform().copied().unwrap_or_default();
        self.dirty = true;
    }

    pub fn snapshot(
        &mut self,
        scale: f32,
        title: &str,
        new_id: extern "C" fn() -> u64,
        append: extern "C" fn(&SnapshotNode, *mut c_void),
        data: *mut c_void,
    ) -> bool {
        if !std::mem::take(&mut self.dirty) {
            return false;
        }
        self.click_targets.clear();
        let Some(root) = self.document.root else {
            return true;
        };

        let viewport_transform = Affine::scale(1.0 / f64::from(scale)) * self.viewport_transform;
        let viewport_bounds = viewport_transform.transform_rect_bbox(self.viewport_bounds);
        let mut visited = HashSet::new();
        let mut pending = vec![(root, usize::MAX, viewport_transform, false)];
        let mut next_index = 0;
        while let Some((id, mut parent, transform, hidden)) = pending.pop() {
            let Some((node, stable_id)) = self.document.nodes.get_mut(&id) else {
                continue;
            };
            if !visited.insert(id) {
                continue;
            }

            let hidden = hidden || node.is_hidden();
            let transform = transform * node.transform().copied().unwrap_or_default();
            let is_root = id == root;
            if !hidden && let Some((role, name)) = snapshot_content(node, is_root.then_some(title))
            {
                let bounds = if is_root {
                    viewport_bounds
                } else {
                    node.bounds()
                        .map(|bounds| transform.transform_rect_bbox(bounds))
                        .unwrap_or_default()
                };
                if *stable_id == 0 {
                    *stable_id = new_id();
                }

                let disabled = node.is_disabled();
                let clickable = !disabled && node.supports_action(Action::Click);
                let focused = self.document.focus == Some(id);
                let focusable = !is_root && (focused || node.supports_action(Action::Focus));
                if clickable {
                    self.click_targets.insert(*stable_id, id);
                }
                append(
                    &SnapshotNode {
                        id: *stable_id,
                        parent,
                        role,
                        focused,
                        focusable,
                        disabled,
                        clickable,
                        name: name.as_ptr().cast(),
                        name_length: name.len(),
                        x: bounds.x0 as f32,
                        y: bounds.y0 as f32,
                        width: bounds.width() as f32,
                        height: bounds.height() as f32,
                    },
                    data,
                );
                parent = next_index;
                next_index += 1;
            }
            pending.extend(
                node.children()
                    .iter()
                    .rev()
                    .map(|&child| (child, parent, transform, hidden)),
            );
        }
        self.document.nodes.retain(|id, _| visited.contains(id));
        true
    }

    pub fn click(&self, id: u64) -> Option<ActionRequest> {
        Some(ActionRequest {
            action: Action::Click,
            target_tree: self.document_id?,
            target_node: *self.click_targets.get(&id)?,
            data: None,
        })
    }
}

fn snapshot_content<'a>(node: &'a Node, title: Option<&'a str>) -> Option<(SnapshotRole, &'a str)> {
    if let Some(title) = title {
        return Some((SnapshotRole::Document, title));
    }
    let role = match node.role() {
        Role::GenericContainer | Role::RootWebArea => return None,
        Role::TextRun => {
            let text = node.value()?.trim();
            return (!text.is_empty()).then_some((SnapshotRole::Label, text));
        }
        Role::Label => SnapshotRole::Label,
        Role::Splitter => SnapshotRole::Separator,
        Role::List | Role::DescriptionList => SnapshotRole::List,
        Role::Document => SnapshotRole::Document,
        Role::Heading => SnapshotRole::Heading,
        Role::Link => SnapshotRole::Link,
        _ => SnapshotRole::Group,
    };
    Some((role, node.label().unwrap_or_default()))
}
