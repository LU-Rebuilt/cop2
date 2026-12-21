# Use the job fixture's triangle meshes with synthetic client connectors.
string(RANDOM LENGTH 12 suffix)
set(root "${CMAKE_CURRENT_BINARY_DIR}/pet-${suffix}")
execute_process(COMMAND "${API}" "${root}" COMMAND_ERROR_IS_FATAL ANY)
file(MAKE_DIRECTORY "${root}/Primitives")
file(WRITE "${root}/Materials.xml" "<Materials><Material MatID='330' Red='25' Green='75' Blue='255' Alpha='255' MaterialType='shinyPlastic'/></Materials>")
file(WRITE "${root}/Primitives/2540.xml" "<Primitive><Connectivity>
    <Axel type='7' angle='-90' az='1' tx='-.4' ty='.248' tz='.8' length='.35'/>
    <Axel type='7' angle='-90' az='1' tx='.85' ty='.248' tz='.8' length='.35'/>
</Connectivity></Primitive>")
file(WRITE "${root}/Primitives/2555.xml" "<Primitive><Connectivity>
    <Axel type='6' angle='90' az='1' tx='.1' ty='1.208' length='.2'/>
    <Custom2DField type='23' width='0' ty='1'>0:1:1</Custom2DField>
    <Custom2DField type='22' width='0'>5:1:1</Custom2DField>
    <Axel type='2' length='.4' tz='.6'/>
    <Axel type='19' length='.4'/>
    <Hinge type='42' tx='.6'/>
    <Hinge type='43'/>
</Connectivity></Primitive>")
execute_process(COMMAND "${CMAKE_COMMAND}" -E tar cf res/brickdb.zip --format=zip
    Materials.xml Primitives/2540.xml Primitives/2555.xml
    WORKING_DIRECTORY "${root}" COMMAND_ERROR_IS_FATAL ANY)

function(part id design transform)
    set(bricks "${bricks}<Brick refID='${id}' designID='${design}'><Part refID='${id}' designID='${design}' materials='330'><Bone refID='${id}' transformation='${transform}'/></Part></Brick>" PARENT_SCOPE)
endfunction()
function(check expected)
    file(WRITE "${root}/input.lxfml" "<LXFML versionMajor='5'><Bricks>${bricks}</Bricks></LXFML>")
    execute_process(COMMAND "${CLI}" inspect input.lxfml --client . --type automatic
        WORKING_DIRECTORY "${root}" OUTPUT_VARIABLE report COMMAND_ERROR_IS_FATAL ANY)
    string(JSON type GET "${report}" modelType)
    if(NOT type STREQUAL expected)
        message(FATAL_ERROR "Expected ${expected}, got ${report}")
    endif()
endfunction()

set(unit "1,0,0,0,1,0,0,0,1")
part(0 2540 "${unit},0,0,0")
part(1 2540 "-1,0,0,0,1,0,0,0,-1,.8,-.32,0")
part(2 2555 "${unit},1,-.96,.8")
part(3 2555 "${unit},-.2,-.96,.8")
part(4 2555 "${unit},1,-1.28,-.8")
check(brick-build)
part(5 2555 "${unit},-.2,-1.28,-.8")
check(quadruped-pet)
part(6 2555 "${unit},1,.04,.8")
check(quadruped-pet)
set(base "${bricks}")
# A pin and a hinge extend one limb. Moving the hinge to bridge two
# front legs must reject the whole assembly.
part(7 2555 "${unit},1,.04,1.4")
part(8 2555 "${unit},1.6,.04,1.4")
check(quadruped-pet)
set(bricks "${base}")
part(7 2555 "${unit},.4,-.96,.8")
check(brick-build)
set(bricks "${base}")
part(7 2555 "${unit},3,.04,.8")
check(brick-build)
file(REMOVE_RECURSE "${root}")
