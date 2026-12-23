// 093D: how to give a design form and finish, and how to look at it. Starting
// points for proportion and detail, never fabrication rules; the user's stated
// dimensions, process and style come first.
static arkjson::Value formGuide093D(){
    using V=arkjson::Value;V out=V::makeObj();auto list=[](std::initializer_list<const char*> strings){V a=V::makeArr();for(auto s:strings)a.arr.push_back(V::makeStr(s));return a;};
    out.set("form",list({
        "Start with the whole: overall size, the two or three main proportions and the silhouette in front, side and top view. Make those parameters before any detail.",
        "Give the outer form one logic and derive the parts from it: outline sketch, extrude/loft/revolve, large rounds, shell, then split_plane into halves. Halves cut from one form meet exactly; halves drawn separately do not.",
        "Use a family of radii, not one value everywhere and not none: large on the silhouette, medium where a hand touches, small (about 0.5 to 1 mm) to break the edges that remain. Round before shell, by more than the wall; break small edges last. If every edge is sharp, the form is still a block.",
        "Curved bodies: loft through 3 to 6 closed sections that keep the same point count and order, or revolve one profile with arcs. A dense polyline makes facets, not a curve."}));
    out.set("finish",list({
        "Show how parts meet: a parting line with an even reveal (about 0.3 to 0.6 mm on hand-held size), a small even clearance around keys, glass and inserts (about 0.1 to 0.3 mm). Keep each gap a parameter.",
        "Add the details that explain making and use: ribs and screw seats where load or screws go, a grip or thumb recess where the hand goes, vents, feet, a hinge with a real pin. Model one and pattern it on a shared axis with equal spacing.",
        "Make every separate physical piece its own feature and place it with assembly.add; fix the base and join what moves with a mate and limits.",
        "Give each part a material look with appearance:{base_color:[r,g,b],roughness,metallic}: two or three calm tones and at most one accent. Do not leave a finished product in one default grey."}));
    out.set("look",list({
        "Look at the design, do not only measure it: snapshot {view:sheet} returns iso, front, right and top in one image, orthographic views at one scale. Look after the first whole form, after each group of details, on a candidate_id before a risky apply, and at the end.",
        "Check in the picture: silhouette and proportions against the request, corners that turned inward, missing or floating parts, alignment, repeated spacing. Valid B-rep, volume and mates say nothing about these.",
        "snapshot {section:{axis:x|y|z,offset_mm?}} shows walls, fits and what is inside; part_colors:true names each part; views:[...] picks other sides; motion with frames shows a recorded motion as one image, with attached cables following.",
        "collision_inspect {scope:design} lists parts that touch nothing, parts inside each other, parts never placed and out-of-date motions. Correct what is not intended; say what is."}));
    out.set("examples",V::makeStr("agent_onboard {topic:examples,query:words} finds a finished design built this way; {topic:examples,example:name} returns its commands and a picture. Read one close to the task before starting, then design the user's own form."));
    V names=V::makeArr();for(const auto& example:designExamples()){V row=V::makeObj();row.set("example",V::makeStr(example.name));row.set("title",V::makeStr(example.title));names.arr.push_back(row);}out.set("available_examples",names);
    out.set("scope",V::makeStr("Numbers are visual starting points for hand-held size; scale them with the object. They do not certify strength, fit or a manufacturing process, and the user's own requirements win."));
    return out;
}
