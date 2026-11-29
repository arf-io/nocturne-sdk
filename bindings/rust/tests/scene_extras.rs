//! Scene context queries and the stock simulation view element.

use nocturne::raw;
use nocturne::{LabelStyle, Scene, SceneField, SceneOp, SceneOptions, Size};
use std::cell::RefCell;
use std::rc::Rc;

#[test]
fn an_element_op_reads_the_trial_model_and_its_authored_fields() {
    type Seen = (usize, Vec<(String, String)>, String, u64);
    let seen: Rc<RefCell<Vec<Seen>>> = Rc::default();
    let log = seen.clone();
    let mut scene = Scene::new(SceneOptions::default()).unwrap();
    scene.register_stock().unwrap();
    scene
        .register_op(SceneOp::new(
            "echo",
            raw::NT_SCENE_OP_ELEMENT,
            vec![SceneField::new("text", raw::NT_SCENE_STRING)],
            move |context, args| {
                let elements: Vec<_> = (0..context.element_count())
                    .filter_map(|i| context.element_at(i))
                    .collect();
                let (json, op) = context.authored(context.element()).unwrap();
                assert_eq!(op, "echo");
                log.borrow_mut().push((
                    context.element_count(),
                    elements,
                    json,
                    context.authored_time(),
                ));
                context.realize_label(
                    args.get("text").text(),
                    LabelStyle {
                        width: raw::NtWidthPolicy {
                            ambiguous: raw::NT_WIDTH_ONE,
                            emoji: raw::NT_WIDTH_TWO,
                        },
                        tab_stop: 4,
                        color: nocturne::CellStyle {
                            foreground: nocturne::Rgba::opaque(255, 255, 255),
                            background: nocturne::Rgba::opaque(0, 0, 0),
                        },
                        ..Default::default()
                    },
                )
            },
        ))
        .unwrap();
    scene
        .command(r#"[{"op":"box","id":"col","kind":"column"},{"op":"echo","id":"e","parent":"col","text":"hi"}]"#)
        .unwrap();
    let seen = seen.borrow();
    let (count, elements, json, _time) = seen.last().unwrap();
    assert_eq!(*count, 2);
    assert_eq!(elements[0], ("col".to_owned(), "box".to_owned()));
    assert!(json.contains("\"text\"") && json.contains("hi"), "{json}");
    let rows = scene
        .render(Size {
            columns: 6,
            rows: 2,
        })
        .unwrap()
        .rows();
    assert!(rows.iter().any(|row| row.contains("hi")), "{rows:?}");
}

#[cfg(feature = "simulation")]
#[test]
fn the_simulation_view_is_a_scene_element() {
    let mut scene = Scene::new(SceneOptions::default()).unwrap();
    scene.register_stock().unwrap();
    scene.register_spatial().unwrap();
    scene.register_simulation().unwrap();
    assert!(scene.has_op("simulation-view"));
    scene
        .command(
            r##"{"op":"simulation-view","id":"sim","background":"#0b1424","sampling":"braille",
                 "camera":{"position":[0,6,10],"pitch":-30,"fov":60}}"##,
        )
        .unwrap();
    scene.advance(500_000, raw::NT_MOTION_FULL).unwrap();
    let rows = scene
        .render(Size {
            columns: 30,
            rows: 10,
        })
        .unwrap()
        .rows();
    assert_eq!(rows.len(), 10);
    assert!(scene.help().unwrap().contains("simulation-view"));
}
