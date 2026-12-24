#include "test_harness.h"

#include "engine/animator.h"

#include <string>
#include <vector>

namespace
{
    quark::SAnimatorTransition Connect(int from, int to, const std::string& trigger = "")
    {
        quark::SAnimatorTransition transition;
        transition.m_From = from;
        transition.m_To = to;
        transition.m_HasExitTime = false;
        transition.m_Duration = 0.0f;
        if (!trigger.empty())
        {
            transition.m_vConditions = { { trigger, quark::EAnimatorConditionMode::IF, 0.0f } };
        }
        return transition;
    }

    struct SCombatFixture
    {
        quark::SAnimatorController m_Controller;
        quark::SAnimatorRuntime m_Runtime;
        int m_Idle = -1;
        int m_Rest = -1;
        int m_Combat = -1;
        int m_Punch = -1;
        int m_Kick = -1;

        SCombatFixture()
        {
            using quark::EAnimatorParameterType;
            m_Controller.m_vParameters = { { "Fight", EAnimatorParameterType::TRIGGER, 0.0f },
                                           { "Leave", EAnimatorParameterType::TRIGGER, 0.0f },
                                           { "Heavy", EAnimatorParameterType::BOOL, 0.0f },
                                           { "Tired", EAnimatorParameterType::BOOL, 0.0f } };
            quark::SAnimatorLayer& layer = Layer();
            m_Idle = quark::animator::AddState(layer, "Idle", "", 0.0f, 0.0f);
            m_Rest = quark::animator::AddState(layer, "Rest", "", 0.0f, 0.0f);
            m_Combat = quark::animator::AddMachine(layer, "Combat", 0.0f, 0.0f);
            m_Punch = quark::animator::AddState(layer, "Punch", "", 0.0f, 0.0f, m_Combat);
            m_Kick = quark::animator::AddState(layer, "Kick", "", 0.0f, 0.0f, m_Combat);
            layer.m_vTransitions = { Connect(m_Idle, m_Combat, "Fight"),
                                     Connect(quark::animator::ENTRY, m_Kick, "Heavy"),
                                     Connect(m_Punch, quark::animator::EXIT, "Leave"),
                                     Connect(m_Kick, quark::animator::EXIT, "Leave"),
                                     Connect(m_Combat, m_Rest, "Tired") };
            layer.m_vTransitions[1].m_Machine = m_Combat;
        }

        quark::SAnimatorLayer& Layer()
        {
            return m_Controller.m_vLayers.front();
        }

        void Set(const std::string& name)
        {
            quark::animator::SetParameter(m_Controller, m_Runtime, quark::animator::FindParameter(m_Controller, name),
                                          1.0f);
        }

        std::string Step()
        {
            quark::animator::Advance(m_Controller, m_Runtime, 0.1f, {}, nullptr);
            const quark::SAnimatorState* pState = quark::animator::GetCurrentState(m_Controller, m_Runtime, 0);
            return pState ? pState->m_Name : "";
        }
    };
} // anonymous

TEST(AnimatorMachines, EntersTheDefaultStateAndExitsToTheParent)
{
    SCombatFixture fixture;
    CHECK(fixture.Step() == "Idle");
    fixture.Set("Fight");
    CHECK(fixture.Step() == "Punch");
    fixture.Set("Leave");
    CHECK(fixture.Step() == "Idle");
}

TEST(AnimatorMachines, UsesEntryAndMachineTransitions)
{
    SCombatFixture fixture;
    CHECK(fixture.Step() == "Idle");
    fixture.Set("Heavy");
    fixture.Set("Tired");
    fixture.Set("Fight");
    CHECK(fixture.Step() == "Kick");
    fixture.Set("Leave");
    CHECK(fixture.Step() == "Rest");
}

TEST(AnimatorMachines, NestedMachinesResolveAndSurviveJson)
{
    SCombatFixture fixture;
    quark::SAnimatorLayer& layer = fixture.Layer();
    const int air = quark::animator::AddMachine(layer, "Air", 0.0f, 0.0f, fixture.m_Combat);
    const int dive = quark::animator::AddState(layer, "Punch", "", 0.0f, 0.0f, air);
    quark::animator::SetDefaultState(layer, fixture.m_Combat, air);
    CHECK(quark::animator::GetStatePath(layer, layer.m_vStates.back()) == "Combat.Air.Punch");
    CHECK(quark::animator::FromJson(quark::animator::ToJson(fixture.m_Controller)) == fixture.m_Controller);
    CHECK(fixture.Step() == "Idle");
    fixture.Set("Fight");
    fixture.Step();
    CHECK(quark::animator::GetCurrentState(fixture.m_Controller, fixture.m_Runtime, 0)->m_Id == dive);
    CHECK(quark::animator::Play(fixture.m_Controller, fixture.m_Runtime, "Base Layer.Combat.Kick", -1, 0.0f, {}));
    CHECK(quark::animator::GetCurrentState(fixture.m_Controller, fixture.m_Runtime, 0)->m_Id == fixture.m_Kick);
    CHECK(quark::animator::Play(fixture.m_Controller, fixture.m_Runtime, "Combat.Air.Punch", 0, 0.0f, {}));
    CHECK(quark::animator::GetCurrentState(fixture.m_Controller, fixture.m_Runtime, 0)->m_Id == dive);
}

TEST(AnimatorMachines, AnyStateDoesNotReenterItsMachine)
{
    SCombatFixture fixture;
    quark::SAnimatorTransition any = Connect(quark::animator::ANY_STATE, fixture.m_Combat, "Fight");
    any.m_CanTransitionToSelf = false;
    fixture.Layer().m_vTransitions = { any };
    fixture.Step();
    fixture.Set("Fight");
    CHECK(fixture.Step() == "Punch");
    fixture.Set("Fight");
    CHECK(fixture.Step() == "Punch");
    CHECK_NEAR(quark::animator::GetParameter(fixture.m_Controller, fixture.m_Runtime, 0), 1.0f, 0.0001f);
}

TEST(AnimatorMachines, LoopsBetweenMachinesDoNotHang)
{
    quark::SAnimatorController controller;
    quark::SAnimatorLayer& layer = controller.m_vLayers.front();
    const int idle = quark::animator::AddState(layer, "Idle", "", 0.0f, 0.0f);
    const int first = quark::animator::AddMachine(layer, "First", 0.0f, 0.0f);
    const int second = quark::animator::AddMachine(layer, "Second", 0.0f, 0.0f);
    quark::SAnimatorTransition enterFirst = Connect(quark::animator::ENTRY, second);
    enterFirst.m_Machine = first;
    quark::SAnimatorTransition enterSecond = Connect(quark::animator::ENTRY, first);
    enterSecond.m_Machine = second;
    layer.m_vTransitions = { Connect(idle, first), enterFirst, enterSecond };
    quark::SAnimatorRuntime runtime;
    quark::animator::Advance(controller, runtime, 0.1f, {}, nullptr);
    quark::animator::Advance(controller, runtime, 0.1f, {}, nullptr);
    CHECK(quark::animator::GetCurrentState(controller, runtime, 0)->m_Name == "Idle");
}

TEST(AnimatorMachines, MovesAndRemovesNodes)
{
    SCombatFixture fixture;
    quark::SAnimatorLayer& layer = fixture.Layer();
    CHECK(quark::animator::AddState(layer, "Punch", "", 0.0f, 0.0f) > 0);
    CHECK(quark::animator::MoveToMachine(layer, fixture.m_Punch, quark::animator::ROOT_MACHINE));
    const int moved = quark::animator::FindState(layer, fixture.m_Punch);
    CHECK(layer.m_vStates[static_cast<size_t>(moved)].m_Name == "Punch 0");
    CHECK(quark::animator::GetDefaultState(layer, fixture.m_Combat) == fixture.m_Kick);
    CHECK(!quark::animator::MoveToMachine(layer, fixture.m_Combat, fixture.m_Combat));
    quark::animator::RemoveMachine(layer, fixture.m_Combat);
    CHECK(layer.m_vMachines.empty());
    CHECK(quark::animator::FindState(layer, fixture.m_Kick) < 0);
    CHECK(layer.m_vTransitions.size() == 1);
    CHECK(quark::animator::Clamp(fixture.m_Controller) == fixture.m_Controller);
}

TEST(AnimatorMachines, ClampRepairsBrokenMachines)
{
    SCombatFixture fixture;
    quark::SAnimatorLayer& layer = fixture.Layer();
    layer.m_vMachines[0].m_Parent = fixture.m_Combat;
    layer.m_vMachines[0].m_DefaultState = 999;
    layer.m_vStates[0].m_Machine = 777;
    const quark::SAnimatorLayer clamped = quark::animator::Clamp(fixture.m_Controller).m_vLayers.front();
    CHECK(clamped.m_vMachines[0].m_Parent == quark::animator::ROOT_MACHINE);
    CHECK(clamped.m_vMachines[0].m_DefaultState == fixture.m_Punch);
    CHECK(clamped.m_vStates[0].m_Machine == quark::animator::ROOT_MACHINE);
}
