-- Answers what the test sends, and asks it for something.

function start()
    ros.subscribe("script/in", "geometry_msgs/msg/PoseStamped", function(message)
        ros.publish("script/out", "geometry_msgs/msg/PoseStamped", {
            header = {frame_id = message.header.frame_id .. "!"},
            pose = {position = {x = message.pose.position.x * 2}},
        })
    end)
    ros.subscribe("script/ask", "std_msgs/msg/Bool", function(message)
        ros.call("script/service", "std_srvs/srv/SetBool", {data = message.data}, function(answer)
            ros.publish("script/answer", "std_msgs/msg/String", {data = answer and answer.message or "nobody"})
        end)
    end)
end
